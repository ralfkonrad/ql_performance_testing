// SPDX-FileCopyrightText: 2026 Ralf Konrad Eckel
// SPDX-License-Identifier: MIT

#include "TestSuiteFixture.hpp"
#include <rke/common/SwapPortfolioSetup.hpp>
#include <ql/patterns/observable.hpp>
#include <ql/qldefines.hpp>
#include <ql/shared_ptr.hpp>
#include <boost/test/unit_test.hpp>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

using namespace QuantLib;

// The garbage collector of a JVM or .NET destroys observers on its own thread while the program's
// thread notifies them, the one case QL_ENABLE_THREAD_SAFE_OBSERVER_PATTERN is there for. The
// first three cases force the timing, so the same code runs on both observers and shows what goes
// wrong on the plain one: a record in the observer, never a crash, since its destructor waits
// until the notification is over. Checks run on the program's thread only, because Boost.Test's
// macros are not thread-safe.
namespace RKE::TestSuite {
    namespace {
#ifdef QL_ENABLE_THREAD_SAFE_OBSERVER_PATTERN
        constexpr bool threadSafeObserver = true;
#else
        constexpr bool threadSafeObserver = false;
#endif

        // A one-shot signal between the two threads. A wait gives up after ten seconds and returns
        // false, so an observer that makes one thread wait for the other fails its case instead of
        // hanging the suite.
        class Event {
          public:
            void set() {
                {
                    const auto lock = std::scoped_lock(mutex_);
                    isSet_ = true;
                }
                condition_.notify_all();
            }

            [[nodiscard]] bool wait() {
                auto lock = std::unique_lock(mutex_);
                return condition_.wait_for(lock, std::chrono::seconds(10),
                                           [this] { return isSet_; });
            }

          private:
            std::mutex mutex_;
            std::condition_variable condition_;
            bool isSet_ = false;
        };

        // The garbage collector: lets go of what the program has dropped, in the order of the
        // drops, on its own thread. Its destructor returns once nothing is left.
        class Collector { // NOLINT(cppcoreguidelines-special-member-functions)
          public:
            Collector() : thread_([this] { run(); }) {}

            ~Collector() {
                {
                    const auto lock = std::scoped_lock(mutex_);
                    isClosed_ = true;
                }
                condition_.notify_all();
                thread_.join();
            }

            void drop(ext::shared_ptr<void> garbage) {
                {
                    const auto lock = std::scoped_lock(mutex_);
                    garbage_.push_back(std::move(garbage));
                }
                condition_.notify_all();
            }

            // Sets the event once everything dropped before has been let go.
            void dropSignal(Event& event) {
                drop(ext::shared_ptr<void>(static_cast<void*>(nullptr),
                                           [&event](void*) { event.set(); }));
            }

          private:
            void run() {
                while (true) {
                    auto batch = std::vector<ext::shared_ptr<void>>();
                    {
                        auto lock = std::unique_lock(mutex_);
                        condition_.wait(lock, [this] { return isClosed_ || !garbage_.empty(); });
                        if (garbage_.empty()) {
                            return;
                        }
                        batch.swap(garbage_);
                    }
                    for (auto& garbage : batch) {
                        garbage.reset();
                    }
                }
            }

            std::mutex mutex_;
            std::condition_variable condition_;
            std::vector<ext::shared_ptr<void>> garbage_;
            bool isClosed_ = false;
            // Last, so that it starts on members that exist.
            std::thread thread_;
        };

        class CountingObserver : public Observer {
          public:
            void update() override { ++updates_; }

            [[nodiscard]] Size updates() const { return updates_; }

          private:
            Size updates_ = 0;
        };

        using CountingObservers = std::vector<ext::shared_ptr<CountingObserver>>;

        CountingObservers makeCountingObservers(const ext::shared_ptr<Observable>& observable) {
            auto observers = CountingObservers();
            for (Size i = 0; i < 10; ++i) {
                observers.push_back(ext::make_shared<CountingObserver>());
                observers.back()->registerWith(observable);
            }
            return observers;
        }

        // What the two threads tell each other, and what went wrong. It outlives the observers.
        struct Scenario {
            Event destructorEntered;
            Event letGo;
            Event notificationOver;
            std::atomic<bool> isBeingDestroyed = false;
            std::atomic<bool> isUpdating = false;
            std::atomic<bool> updatedWhileBeingDestroyed = false;
            std::atomic<bool> destroyedWhileUpdating = false;
            std::atomic<bool> timedOut = false;
        };

        // A case can't choose where a notification reaches an observer, since neither observable
        // promises an order. The observers of a group are therefore all alike, and the one updated
        // when half of them have been is the one that acts: some of the others were updated
        // already, the rest are still to come.
        constexpr Size groupSize = 20;

        struct ObserverGroup {
            std::vector<ext::shared_ptr<Observer>> members;
            Size updates = 0;

            // True once, in the update of the member that acts.
            [[nodiscard]] bool reachedActingMember() { return ++updates == groupSize / 2; }
        };

        template <class T>
        void registerGroup(ObserverGroup& group,
                           const ext::shared_ptr<Observable>& observable,
                           Scenario* scenario,
                           Collector* collector) {
            for (Size i = 0; i < groupSize; ++i) {
                group.members.push_back(ext::make_shared<T>(scenario, collector, &group));
                group.members.back()->registerWith(observable);
            }
        }

        // Stays in its destructor until the notification is over: no longer whole, and still
        // registered, because only ~Observer unregisters.
        class SlowlyDestroyedObserver // NOLINT(cppcoreguidelines-special-member-functions)
        : public Observer {
          public:
            explicit SlowlyDestroyedObserver(Scenario* scenario) : scenario_(scenario) {}

            ~SlowlyDestroyedObserver() override {
                scenario_->isBeingDestroyed = true;
                scenario_->destructorEntered.set();
                if (!scenario_->notificationOver.wait()) {
                    scenario_->timedOut = true;
                }
            }

            void update() override {
                if (scenario_->isBeingDestroyed) {
                    scenario_->updatedWhileBeingDestroyed = true;
                }
            }

          private:
            Scenario* scenario_;
        };

        // The acting member drops the last reference to itself during its update, and owns the
        // others, as a swap owns its coupons.
        class SelfDroppingObserver // NOLINT(cppcoreguidelines-special-member-functions)
        : public Observer {
          public:
            SelfDroppingObserver(Scenario* scenario, Collector* collector, ObserverGroup* group)
            : scenario_(scenario), collector_(collector), group_(group) {}

            ~SelfDroppingObserver() override {
                scenario_->isBeingDestroyed = true;
                if (scenario_->isUpdating) {
                    scenario_->destroyedWhileUpdating = true;
                    scenario_->letGo.set();
                    if (!scenario_->notificationOver.wait()) {
                        scenario_->timedOut = true;
                    }
                }
            }

            void update() override {
                if (!group_->reachedActingMember()) {
                    return;
                }
                auto self = ext::shared_ptr<Observer>();
                for (auto& member : group_->members) {
                    if (member.get() == this) {
                        self = std::move(member);
                    } else {
                        owned_.push_back(std::move(member));
                    }
                }
                group_->members.clear();

                scenario_->isUpdating = true;
                collector_->drop(std::move(self));
                collector_->dropSignal(scenario_->letGo);
                if (!scenario_->letGo.wait()) {
                    scenario_->timedOut = true;
                }
                scenario_->isUpdating = false;
            }

          private:
            Scenario* scenario_;
            Collector* collector_;
            ObserverGroup* group_;
            std::vector<ext::shared_ptr<Observer>> owned_;
        };

        // The acting member drops the others during its update and waits until they are destroyed.
        class DroppingObserver : public Observer {
          public:
            DroppingObserver(Scenario* scenario, Collector* collector, ObserverGroup* group)
            : scenario_(scenario), collector_(collector), group_(group) {}

            void update() override {
                if (!group_->reachedActingMember()) {
                    return;
                }
                for (auto& member : group_->members) {
                    if (member.get() != this) {
                        collector_->drop(std::move(member));
                    }
                }
                collector_->dropSignal(scenario_->letGo);
                if (!scenario_->letGo.wait()) {
                    scenario_->timedOut = true;
                }
            }

          private:
            Scenario* scenario_;
            Collector* collector_;
            ObserverGroup* group_;
        };

        // Around a group, so that a walk in the order of registration meets them on both sides.
        CountingObservers appendCountingObservers(CountingObservers observers,
                                                  const ext::shared_ptr<Observable>& observable) {
            for (auto& observer : makeCountingObservers(observable)) {
                observers.push_back(std::move(observer));
            }
            return observers;
        }

        void checkNotifiedOnce(const CountingObservers& observers) {
            for (const auto& observer : observers) {
                BOOST_CHECK_EQUAL(observer->updates(), 1);
            }
        }
    }

    BOOST_FIXTURE_TEST_SUITE(RkeQLExtTestSuite, TestSuiteFixture)

    BOOST_AUTO_TEST_SUITE(GarbageCollectionTests)

    BOOST_AUTO_TEST_CASE(
        testCollectorDestroysNotifiedObserver) { // NOLINT(misc-use-internal-linkage):
                                                 // the struct is the macro's
        BOOST_TEST_MESSAGE("Only the plain observable notifies an observer that the garbage "
                           "collector is destroying");
        const auto observable = ext::make_shared<Observable>();
        auto scenario = Scenario();
        {
            auto collector = Collector();
            auto observer = ext::make_shared<SlowlyDestroyedObserver>(&scenario);
            observer->registerWith(observable);
            collector.drop(std::move(observer));
            BOOST_CHECK(scenario.destructorEntered.wait());

            observable->notifyObservers();
            scenario.notificationOver.set();
        }
        BOOST_CHECK(!scenario.timedOut);
        BOOST_CHECK_EQUAL(scenario.updatedWhileBeingDestroyed, !threadSafeObserver);
    }

    BOOST_AUTO_TEST_CASE(
        testCollectorDropsLastReferenceDuringUpdate) { // NOLINT(misc-use-internal-linkage):
                                                       // the struct is the macro's
        BOOST_TEST_MESSAGE("Only the plain observable lets the garbage collector destroy an "
                           "observer during its update");
        const auto observable = ext::make_shared<Observable>();
        auto scenario = Scenario();
        auto group = ObserverGroup();
        auto survivors = makeCountingObservers(observable);
        {
            auto collector = Collector();
            registerGroup<SelfDroppingObserver>(group, observable, &scenario, &collector);
            survivors = appendCountingObservers(std::move(survivors), observable);

            observable->notifyObservers();
            // The thread-safe notification kept the observer alive and then destroyed it on this
            // thread. The plain one kept nothing: the collector is in the destructor.
            BOOST_CHECK(scenario.isBeingDestroyed);
            scenario.notificationOver.set();
        }
        BOOST_CHECK(!scenario.timedOut);
        BOOST_CHECK_EQUAL(scenario.destroyedWhileUpdating, !threadSafeObserver);
        // The thread-safe notification destroyed the members still to come with the acting one.
        // The plain one reached them all, since the collector was still in the destructor.
        const auto groupUpdates = threadSafeObserver ? groupSize / 2 : groupSize;
        BOOST_CHECK_EQUAL(group.updates, groupUpdates);
        checkNotifiedOnce(survivors);

        // The observable has forgotten the destroyed observers and still knows the others.
        observable->notifyObservers();
        BOOST_CHECK_EQUAL(group.updates, groupUpdates);
        BOOST_CHECK_EQUAL(survivors.front()->updates(), 2);
        BOOST_CHECK_EQUAL(survivors.back()->updates(), 2);
    }

    BOOST_AUTO_TEST_CASE(testCollectorDoesNotWaitForTheWalk) { // NOLINT(misc-use-internal-linkage):
                                                               // the struct is the macro's
        BOOST_TEST_MESSAGE("The garbage collector destroys observers while another one of the "
                           "same observable is updating");
        const auto observable = ext::make_shared<Observable>();
        auto scenario = Scenario();
        auto group = ObserverGroup();
        auto survivors = makeCountingObservers(observable);
        {
            auto collector = Collector();
            registerGroup<DroppingObserver>(group, observable, &scenario, &collector);
            survivors = appendCountingObservers(std::move(survivors), observable);

            observable->notifyObservers();
        }
        BOOST_CHECK(!scenario.timedOut);
        // The members still to come were destroyed before the walk reached them.
        BOOST_CHECK_EQUAL(group.updates, groupSize / 2);
        checkNotifiedOnce(survivors);
    }

    // The plain observer races on freed memory here, which may crash, hang or pass by luck.
#ifdef QL_ENABLE_THREAD_SAFE_OBSERVER_PATTERN
    BOOST_AUTO_TEST_CASE(
        testCollectorDestroysSwapsDuringRelinks) { // NOLINT(misc-use-internal-linkage):
                                                   // the struct is the macro's
        BOOST_TEST_MESSAGE("Swaps keep their NPVs while the garbage collector destroys others on "
                           "the same curve");
        // One swap on each maturity.
        constexpr Size swapsPerRound = 35;
        constexpr Size rounds = 50;
        constexpr Size relinksPerRound = 10;

        const auto data = Common::SwapPortfolioData();
        auto market = Common::makeSwapMarket(data);

        // Without a collector, on the shifted curve first.
        const auto reference = Common::makeSwaps(data, market, swapsPerRound);
        const auto shiftedNpv = Common::relinkAndReprice(market, reference);
        const auto npv = Common::relinkAndReprice(market, reference);

        auto dropped = std::vector<ext::weak_ptr<VanillaSwap>>();
        {
            auto collector = Collector();
            for (Size round = 0; round < rounds; ++round) {
                auto swaps = Common::makeSwaps(data, market, swapsPerRound);
                const auto roundNpv = Common::relinkAndReprice(market, swaps);
                const auto isShifted = market.handle.currentLink() == market.shiftedCurve;
                BOOST_CHECK_EQUAL(roundNpv, isShifted ? shiftedNpv : npv);

                for (auto& swap : swaps) {
                    dropped.emplace_back(swap);
                    collector.drop(std::move(swap));
                }
                // Even, so that with the one relink of the repricing the rounds take turns on the
                // two curves.
                for (Size relink = 0; relink < relinksPerRound; ++relink) {
                    Common::relinkCurve(market);
                }
            }
        }
        for (const auto& swap : dropped) {
            BOOST_CHECK(swap.expired());
        }
    }
#endif

    BOOST_AUTO_TEST_SUITE_END()

    BOOST_AUTO_TEST_SUITE_END()
}
