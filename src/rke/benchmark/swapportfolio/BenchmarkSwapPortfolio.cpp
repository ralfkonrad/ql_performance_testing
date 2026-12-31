// SPDX-FileCopyrightText: 2026 Ralf Konrad Eckel
// SPDX-License-Identifier: MIT

#include <rke/common/SwapPortfolioSetup.hpp>
#include <ql/qldefines.hpp>
#include <benchmark/benchmark.h>
#ifdef QL_ENABLE_THREAD_SAFE_OBSERVER_PATTERN
#    include <algorithm>
#    include <chrono>
#    include <future>
#endif

using namespace RKE::Common;

namespace RKE::Benchmark {
    // The observer pattern under a portfolio of productionSwaps swaps. The operations come from
    // rke_common, so rke_profile_swapportfolio measures exactly what is timed here. Run them from
    // a preset and its -thread-safe-observer twin for the cost of
    // QL_ENABLE_THREAD_SAFE_OBSERVER_PATTERN. SwapPortfolioCollect is the exception: it needs the
    // switch, and callgrind, which runs one thread at a time, cannot count it.
    namespace {
        // Building and destroying the swaps: registering, and the observers' destructors.
        void BM_SwapPortfolioBuild(benchmark::State& state) {
            const auto data = SwapPortfolioData();
            const auto market = makeSwapMarket(data);

            for (const auto _ : state) { // NOLINT(clang-analyzer-deadcode.DeadStores)
                auto coupons = buildAndDestroySwaps(data, market, productionSwaps);
                benchmark::DoNotOptimize(coupons);
            }
        }

        BENCHMARK(BM_SwapPortfolioBuild)
            ->Name("SwapPortfolioBuild")
            ->Unit(benchmark::kMillisecond)
            ->Iterations(10);

        // A relink that nothing reprices after: the notification alone.
        void BM_SwapPortfolioRelink(benchmark::State& state) {
            const auto data = SwapPortfolioData();
            auto market = makeSwapMarket(data);
            const auto swaps = makeSwaps(data, market, productionSwaps);

            for (const auto _ : state) { // NOLINT(clang-analyzer-deadcode.DeadStores)
                relinkCurve(market);
                benchmark::ClobberMemory();
            }
        }

        BENCHMARK(BM_SwapPortfolioRelink)
            ->Name("SwapPortfolioRelink")
            ->Unit(benchmark::kMillisecond)
            ->Iterations(1000);

        // A relink and the portfolio's NPV on the new curve, the loop of a bump-and-reprice run.
        void BM_SwapPortfolioReprice(benchmark::State& state) {
            const auto data = SwapPortfolioData();
            auto market = makeSwapMarket(data);
            const auto swaps = makeSwaps(data, market, productionSwaps);

            for (const auto _ : state) { // NOLINT(clang-analyzer-deadcode.DeadStores)
                auto npv = relinkAndReprice(market, swaps);
                benchmark::DoNotOptimize(npv);
            }
        }

        BENCHMARK(BM_SwapPortfolioReprice)
            ->Name("SwapPortfolioReprice")
            ->Unit(benchmark::kMillisecond)
            ->Iterations(100);

        // One curve from its helpers to its destruction, on the 6M deposit and 35 swap quotes. It
        // does not depend on the portfolio size.
        void BM_SwapPortfolioBootstrap(benchmark::State& state) {
            const auto data = SwapPortfolioData();
            const auto market = makeSwapMarket(data);

            for (const auto _ : state) { // NOLINT(clang-analyzer-deadcode.DeadStores)
                auto discount = bootstrapAndDestroyCurve(data, market);
                benchmark::DoNotOptimize(discount);
            }
        }

        BENCHMARK(BM_SwapPortfolioBootstrap)
            ->Name("SwapPortfolioBootstrap")
            ->Unit(benchmark::kMillisecond)
            ->Iterations(10);

        // The plain observer races on freed memory here.
#ifdef QL_ENABLE_THREAD_SAFE_OBSERVER_PATTERN
        using Milliseconds = std::chrono::duration<double, std::milli>;

        template <typename Operation>
        Milliseconds timed(Operation operation) {
            const auto start = std::chrono::steady_clock::now();
            operation();
            return std::chrono::steady_clock::now() - start;
        }

        // What the switch is for: the garbage collector of a JVM or .NET destroys productionSwaps
        // swaps on its own thread, while the program relinks the curve they share with as many
        // live ones. With earlier:1 as many again have just been destroyed, and boost::signals2
        // still holds their slots. The time is the collection's; the CPU column also holds the
        // setup of each iteration. The counters are averages: a relink before the collection, a
        // relink during it, the slowest relink of a collection, and the number of relinks during
        // it.
        void BM_SwapPortfolioCollect(benchmark::State& state) {
            const auto data = SwapPortfolioData();
            auto market = makeSwapMarket(data);
            const auto live = makeSwaps(data, market, productionSwaps);
            const auto destroyEarlier = state.range(0) != 0;
            auto npv = relinkAndReprice(market, live);
            benchmark::DoNotOptimize(npv);

            auto before = Milliseconds::zero();
            auto during = Milliseconds::zero();
            auto slowest = Milliseconds::zero();
            auto relinks = 0;
            for (const auto _ : state) { // NOLINT(clang-analyzer-deadcode.DeadStores)
                auto dropped = makeSwaps(data, market, productionSwaps);
                npv = relinkAndReprice(market, dropped);
                benchmark::DoNotOptimize(npv);
                if (destroyEarlier) {
                    auto coupons = buildAndDestroySwaps(data, market, productionSwaps);
                    benchmark::DoNotOptimize(coupons);
                }
                // The first relink after a pricing runs on to the swaps, the later ones do not.
                relinkCurve(market);
                before += timed([&market] { relinkCurve(market); });

                auto collection = std::async(std::launch::async, [&dropped] {
                    return timed([&dropped] { dropped.clear(); });
                });
                auto slowestOfCollection = Milliseconds::zero();
                while (collection.wait_for(Milliseconds::zero()) != std::future_status::ready) {
                    const auto relink = timed([&market] { relinkCurve(market); });
                    during += relink;
                    slowestOfCollection = std::max(slowestOfCollection, relink);
                    ++relinks;
                }
                slowest += slowestOfCollection;
                state.SetIterationTime(std::chrono::duration<double>(collection.get()).count());
            }

            using benchmark::Counter;
            state.counters["relink_before_ms"] = Counter(before.count(), Counter::kAvgIterations);
            state.counters["relink_during_ms"] = during.count() / relinks;
            state.counters["relink_slowest_ms"] = Counter(slowest.count(), Counter::kAvgIterations);
            state.counters["relinks"] = Counter(relinks, Counter::kAvgIterations);
        }

        BENCHMARK(BM_SwapPortfolioCollect)
            ->Name("SwapPortfolioCollect")
            ->ArgName("earlier")
            ->Arg(0)
            ->Arg(1)
            ->Unit(benchmark::kMillisecond)
            ->UseManualTime()
            ->Iterations(10);
#endif
    }
}

BENCHMARK_MAIN();
