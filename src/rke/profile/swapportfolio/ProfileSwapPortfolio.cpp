// SPDX-FileCopyrightText: 2026 Ralf Konrad Eckel
// SPDX-License-Identifier: MIT

// The workload of the BM_SwapPortfolio* benchmarks, without the benchmark harness, for perf and
// valgrind.
//
//     rke_profile_swapportfolio --operation build|relink|reprice|bootstrap
//                               --iterations <operations> --swaps <swaps in the portfolio>
//
// No option has a default. --swaps is required by the first three operations and refused by
// bootstrap, which builds one curve and no portfolio. The setup builds the portfolio that relink
// and reprice work on, which costs more than a relink does, so count one operation alone under
// callgrind, with --toggle-collect on its function in rke_common.

#include <rke/common/SwapPortfolioSetup.hpp>
#include <ql/errors.hpp>
#include <ql/types.hpp>
#include <CLI/CLI.hpp>
#include <cstdint>
#include <exception>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <string>

using namespace RKE::Common;
using namespace QuantLib;

namespace RKE::Profile {
    namespace {
        enum class Operation : std::uint8_t { Build, Relink, Reprice, Bootstrap };

        // No defaults: every member is set from the command line before run() reads it, the
        // zeros being values the range checks refuse. swaps stays 0 under bootstrap.
        struct Arguments {
            std::string operation;
            Size iterations = 0;
            Size swaps = 0;
        };

        // CLI::IsMember validates against the keys and run() looks the value up, so a name
        // accepted here cannot mean something else there. Function-local, since a namespace-scope
        // map's initialization could throw before main().
        const std::map<std::string, Operation>& operations() {
            static const auto instance = std::map<std::string, Operation>{
                {"build", Operation::Build},
                {"relink", Operation::Relink},
                {"reprice", Operation::Reprice},
                {"bootstrap", Operation::Bootstrap},
            };
            return instance;
        }

        void addOptions(CLI::App& app, Arguments& arguments) {
            app.add_option("--operation", arguments.operation,
                           "Build and destroy the swaps, relink their curve, relink and reprice, "
                           "or bootstrap a curve")
                ->required()
                ->check(CLI::IsMember(&operations()));
            app.add_option("--iterations", arguments.iterations, "Runs of the operation")
                ->required()
                ->check(CLI::Range(Size{1}, std::numeric_limits<Size>::max()));
            const auto* swaps =
                app.add_option("--swaps", arguments.swaps,
                               "Swaps in the portfolio, 455 in a production run; required except "
                               "with --operation bootstrap")
                    ->check(CLI::Range(Size{1}, std::numeric_limits<Size>::max()));

            // The final callback runs after CLI11 has checked the required options and the
            // --operation value.
            app.final_callback([&arguments, swaps] {
                const auto isBootstrap =
                    operations().at(arguments.operation) == Operation::Bootstrap;
                QL_REQUIRE(isBootstrap || swaps->count() > 0,
                           "--swaps is required with --operation " << arguments.operation);
                QL_REQUIRE(!isBootstrap || swaps->count() == 0,
                           "--swaps does not apply to --operation bootstrap");
            });
        }

        void run(const Arguments& arguments) {
            const auto data = SwapPortfolioData();
            auto market = makeSwapMarket(data);

            std::cout << arguments.operation << ", ";
            if (arguments.swaps > 0) {
                std::cout << arguments.swaps << " swaps, ";
            }
            std::cout << arguments.iterations << " iterations, " << std::setprecision(17);

            // The result shows that two runs did the same work: the coupons built, the
            // portfolio's NPV on the curve the last relink left, or the discount factor at the
            // curve's last date. An even number of relinks ends on the unshifted curve.
            switch (operations().at(arguments.operation)) {
                case Operation::Build: {
                    Size coupons = 0;
                    for (Size i = 0; i < arguments.iterations; ++i) {
                        coupons = buildAndDestroySwaps(data, market, arguments.swaps);
                    }
                    std::cout << coupons << " coupons\n";
                    break;
                }
                case Operation::Relink: {
                    const auto swaps = makeSwaps(data, market, arguments.swaps);
                    for (Size i = 0; i < arguments.iterations; ++i) {
                        relinkCurve(market);
                    }
                    Real npv = 0.0;
                    for (const auto& swap : swaps) {
                        npv += swap->NPV();
                    }
                    std::cout << "NPV " << npv << '\n';
                    break;
                }
                case Operation::Reprice: {
                    const auto swaps = makeSwaps(data, market, arguments.swaps);
                    Real npv = 0.0;
                    for (Size i = 0; i < arguments.iterations; ++i) {
                        npv = relinkAndReprice(market, swaps);
                    }
                    std::cout << "NPV " << npv << '\n';
                    break;
                }
                case Operation::Bootstrap: {
                    DiscountFactor discount = 0.0;
                    for (Size i = 0; i < arguments.iterations; ++i) {
                        discount = bootstrapAndDestroyCurve(data, market);
                    }
                    std::cout << "discount factor " << discount << '\n';
                    break;
                }
            }
        }
    }
}

int main(int argc, char* argv[]) {
    try {
        auto app = CLI::App("Runs one operation on a swap portfolio repeatedly, for perf and "
                            "valgrind.");
        auto arguments = RKE::Profile::Arguments();
        RKE::Profile::addOptions(app, arguments);
        // Returns from main on a parse error or --help, with CLI11's exit code.
        CLI11_PARSE(app, argc, argv);

        RKE::Profile::run(arguments);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
