// SPDX-FileCopyrightText: 2026 Ralf Konrad Eckel
// SPDX-License-Identifier: MIT

#include "TestSuiteFixture.hpp"
#include <ql/patterns/observable.hpp>
#include <ql/shared_ptr.hpp>
#include <ql/types.hpp>
#include <boost/test/unit_test.hpp>
#include <utility>
#include <vector>

using namespace QuantLib;

namespace RKE::TestSuite {
    namespace {
        // Unregisters all others during its update, never itself: the plain observable's
        // notification stands on the entry of the observer it is updating.
        class UnregisteringObserver : public Observer {
          public:
            using Observers = std::vector<ext::shared_ptr<UnregisteringObserver>>;

            UnregisteringObserver(const Observers* all, ext::shared_ptr<Observable> observable)
            : all_(all), observable_(std::move(observable)) {
                registerWith(observable_);
            }

            void update() override {
                ++updates_;
                for (const auto& observer : *all_) {
                    if (observer.get() != this) {
                        observer->unregisterWith(observable_);
                    }
                }
            }

            [[nodiscard]] Size updates() const { return updates_; }

          private:
            const Observers* all_;
            ext::shared_ptr<Observable> observable_;
            Size updates_ = 0;
        };
    }

    BOOST_FIXTURE_TEST_SUITE(RkeQLExtTestSuite, TestSuiteFixture)

    BOOST_AUTO_TEST_SUITE(ObserverRegistrationTests)

    // Every observer does the same, so it doesn't matter which one is notified first: the
    // thread-safe observable goes by registration, the plain one by address.
    BOOST_AUTO_TEST_CASE(
        testUnregisteredObserverIsNotNotified) { // NOLINT(misc-use-internal-linkage):
                                                 // the struct is the macro's
        BOOST_TEST_MESSAGE("An observer that is unregistered during a notification, before its "
                           "turn, is not notified");
        const auto observable = ext::make_shared<Observable>();
        auto observers = UnregisteringObserver::Observers();
        for (Size i = 0; i < 10; ++i) {
            observers.push_back(ext::make_shared<UnregisteringObserver>(&observers, observable));
        }

        // Every notification reaches the same single observer.
        for (Size notifications = 1; notifications <= 2; ++notifications) {
            observable->notifyObservers();

            Size updates = 0;
            Size notified = 0;
            for (const auto& observer : observers) {
                updates += observer->updates();
                notified += observer->updates() > 0 ? 1 : 0;
            }
            BOOST_CHECK_EQUAL(updates, notifications);
            BOOST_CHECK_EQUAL(notified, 1);
        }
    }

    BOOST_AUTO_TEST_SUITE_END()

    BOOST_AUTO_TEST_SUITE_END()
}
