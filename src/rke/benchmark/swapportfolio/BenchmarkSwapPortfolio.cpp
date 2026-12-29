// SPDX-FileCopyrightText: 2026 Ralf Konrad Eckel
// SPDX-License-Identifier: MIT

#include <rke/common/SwapPortfolioSetup.hpp>
#include <benchmark/benchmark.h>

using namespace RKE::Common;

namespace RKE::Benchmark {
    // The observer pattern under a portfolio of productionSwaps swaps. The operations come from
    // rke_common, so rke_profile_swapportfolio measures exactly what is timed here. Run them from
    // a preset and its -thread-safe-observer twin for the cost of
    // QL_ENABLE_THREAD_SAFE_OBSERVER_PATTERN.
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
    }
}

BENCHMARK_MAIN();
