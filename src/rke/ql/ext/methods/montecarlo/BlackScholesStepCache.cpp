// SPDX-FileCopyrightText: 2026 Ralf Konrad Eckel
// SPDX-License-Identifier: MIT

#include "BlackScholesStepCache.hpp"
#include <rke/ql/ext/processes/StrikeIndependentVolatility.hpp>
#include <array>
#include <cmath>
#include <utility>

using namespace QuantLib;

namespace RKE::QL::Ext {
    BlackScholesStepCache::BlackScholesStepCache(
        const ext::shared_ptr<GeneralizedBlackScholesProcess>& process, const TimeGrid& grid) {
        QL_REQUIRE(process, "null process given");
        // grid.size() - 1 wraps on an empty grid, and reserve() then throws a std::length_error.
        QL_REQUIRE(grid.size() > 1, "the time grid needs at least one step");
        if (!hasStrikeIndependentVolatility(*process)) {
            return;
        }

        const auto x0 = process->x0();
        const auto steps = grid.size() - 1;
        variance_.reserve(steps);
        stdDeviation_.reserve(steps);
        driftFactor_.reserve(steps);
        for (Size i = 0; i < steps; ++i) {
            const auto t0 = grid[i];
            const auto dt = grid.dt(i);
            // Same calls, arguments and evaluation order as
            // GeneralizedBlackScholesProcess::expectation() and stdDeviation().
            const auto var = process->variance(t0, x0, dt);
            const auto drift = ((process->riskFreeRate()
                                     ->forwardRate(t0, t0 + dt, Continuous, NoFrequency, true)
                                     .rate() -
                                 process->dividendYield()
                                     ->forwardRate(t0, t0 + dt, Continuous, NoFrequency, true)
                                     .rate()) *
                                dt) -
                               (0.5 * var);
            variance_.push_back(var);
            stdDeviation_.push_back(std::sqrt(var));
            driftFactor_.push_back(std::exp(drift));
        }

        // Arbitrary points away from zero, one on each side of the mean.
        constexpr std::array<std::pair<Real, Real>, 2> probes{{{1.0, 0.7}, {0.8, -1.3}}};
        for (Size i = 0; i < steps; ++i) {
            for (const auto& [scale, dw] : probes) {
                const auto x = scale * x0;
                const auto expected = process->evolve(grid[i], x, grid.dt(i), dw);
                if (std::fabs(evolve(i, x, dw) - expected) > stepTolerance * std::fabs(expected)) {
                    variance_.clear();
                    stdDeviation_.clear();
                    driftFactor_.clear();
                    return;
                }
            }
        }
        reproducesEvolve_ = true;
    }
}
