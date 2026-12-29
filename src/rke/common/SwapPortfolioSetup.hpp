// SPDX-FileCopyrightText: 2026 Ralf Konrad Eckel
// SPDX-License-Identifier: MIT

#ifndef SWAPPORTFOLIOSETUP_HPP
#define SWAPPORTFOLIOSETUP_HPP

#include <ql/handle.hpp>
#include <ql/indexes/iborindex.hpp>
#include <ql/instruments/vanillaswap.hpp>
#include <ql/termstructures/yieldtermstructure.hpp>
#include <ql/time/period.hpp>
#include <ql/types.hpp>
#include <vector>

namespace RKE::Common {
    // The portfolio of lballabio/QuantLib#973, 400 to 500 swaps with about 25,000 coupons:
    // 13 swaps on each maturity from 1Y to 35Y, 16,380 floating and 8,190 fixed coupons.
    inline constexpr QuantLib::Size productionSwaps = 455;

    // Payer swaps on Euribor6M with an annual fixed leg, and the curve that projects and
    // discounts them: zero rates linear between the nodes, the first at the evaluation date,
    // continuously compounded, Actual365Fixed and NullCalendar. The shifted curve adds shift to
    // every node. The bootstrap quotes are the 6M deposit and one par swap rate per year up to
    // longestMaturity, firstSwapQuote plus swapQuoteStep per year beyond the first.
    struct SwapPortfolioData {
        QuantLib::Real nominal = 100.0;
        QuantLib::Rate fixedRate = 0.025;
        QuantLib::Integer longestMaturity = 35;

        std::vector<QuantLib::Period> curveTenors = {
            QuantLib::Period(1, QuantLib::Years),  QuantLib::Period(2, QuantLib::Years),
            QuantLib::Period(5, QuantLib::Years),  QuantLib::Period(10, QuantLib::Years),
            QuantLib::Period(20, QuantLib::Years), QuantLib::Period(40, QuantLib::Years),
        };
        std::vector<QuantLib::Rate> zeroRates = {0.020, 0.021, 0.022, 0.024, 0.026, 0.028, 0.027};
        QuantLib::Spread shift = 1.0e-4;

        QuantLib::Rate depositQuote = 0.020;
        QuantLib::Rate firstSwapQuote = 0.021;
        QuantLib::Spread swapQuoteStep = 2.0e-4;

        [[nodiscard]] QuantLib::Rate swapQuote(QuantLib::Integer maturity) const {
            return firstSwapQuote + (swapQuoteStep * (maturity - 1));
        }
    };

    // What the swaps share: one index on one relinkable curve. A relink reaches each floating
    // coupon through the index, and each swap through the engine of its own that makeSwaps gives
    // it on the same handle.
    struct SwapMarket {
        QuantLib::ext::shared_ptr<QuantLib::YieldTermStructure> curve;
        QuantLib::ext::shared_ptr<QuantLib::YieldTermStructure> shiftedCurve;
        QuantLib::RelinkableHandle<QuantLib::YieldTermStructure> handle;
        QuantLib::ext::shared_ptr<QuantLib::IborIndex> index;
    };

    using SwapPortfolio = std::vector<QuantLib::ext::shared_ptr<QuantLib::VanillaSwap>>;

    // Sets the evaluation date to 22 Jun 2025 and links the handle to the unshifted curve.
    [[nodiscard]] SwapMarket makeSwapMarket(const SwapPortfolioData& data);

    // Spot-starting payer swaps, the maturities cycling from 1Y to longestMaturity, each with its
    // own DiscountingSwapEngine, as MakeVanillaSwap sets one up by default. Fixed leg annual on
    // Thirty360(BondBasis), floating leg at par coupons whatever QL_USE_INDEXED_COUPON says, both
    // on TARGET, ModifiedFollowing.
    [[nodiscard]] SwapPortfolio
    makeSwaps(const SwapPortfolioData& data, const SwapMarket& market, QuantLib::Size swaps);

    // PiecewiseYieldCurve<Discount, LogLinear> on Actual365Fixed over the bootstrap quotes, with
    // the swaps' conventions. It bootstraps on first use.
    [[nodiscard]] QuantLib::ext::shared_ptr<QuantLib::YieldTermStructure>
    makeBootstrappedCurve(const SwapPortfolioData& data, const SwapMarket& market);

    // The measured work, one function per operation and none of them inline, so that callgrind's
    // --toggle-collect can count one of them without the setup around it.

    // Builds the swaps and destroys them again: registering, and the observers' destructors.
    // Returns the number of coupons built.
    [[nodiscard]] QuantLib::Size buildAndDestroySwaps(const SwapPortfolioData& data,
                                                      const SwapMarket& market,
                                                      QuantLib::Size swaps);

    // Links the handle to the other of the two curves and prices nothing, which leaves the
    // notification alone.
    void relinkCurve(SwapMarket& market);

    // relinkCurve, then the sum of every swap's NPV, which makes the next relink run from each
    // coupon through to its swap.
    [[nodiscard]] QuantLib::Real relinkAndReprice(SwapMarket& market, const SwapPortfolio& swaps);

    // Builds the helpers and the curve, bootstraps it and destroys all of it: registering, the
    // disconnects of simplifyNotificationGraph, and the notifications of the solver's steps.
    // Returns the discount factor at the curve's last date.
    [[nodiscard]] QuantLib::DiscountFactor bootstrapAndDestroyCurve(const SwapPortfolioData& data,
                                                                    const SwapMarket& market);
}

#endif // SWAPPORTFOLIOSETUP_HPP
