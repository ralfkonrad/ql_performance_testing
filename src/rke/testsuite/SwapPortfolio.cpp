// SPDX-FileCopyrightText: 2026 Ralf Konrad Eckel
// SPDX-License-Identifier: MIT

#include "TestSuiteFixture.hpp"
#include <rke/common/SwapPortfolioSetup.hpp>
#include <ql/cashflows/fixedratecoupon.hpp>
#include <ql/instruments/makevanillaswap.hpp>
#include <ql/time/calendars/target.hpp>
#include <ql/time/daycounters/thirty360.hpp>
#include <boost/test/unit_test.hpp>

using namespace QuantLib;

namespace RKE::TestSuite {
    namespace {
        using RKE::Common::bootstrapAndDestroyCurve;
        using RKE::Common::buildAndDestroySwaps;
        using RKE::Common::makeBootstrappedCurve;
        using RKE::Common::makeSwapMarket;
        using RKE::Common::makeSwaps;
        using RKE::Common::productionSwaps;
        using RKE::Common::relinkAndReprice;
        using RKE::Common::relinkCurve;
        using RKE::Common::SwapPortfolio;
        using RKE::Common::SwapPortfolioData;

        // One swap on each maturity.
        constexpr Size oneOfEach = 35;

        // On a nominal of 100. Each of the up to 70 floating coupons takes a ratio of two discount
        // factors less one, so it carries a few roundings of 1.1e-16 times the nominal: 70 * 4 *
        // 1.1e-14 = 3e-12 if none cancel. The largest residual seen is 2.1e-13.
        constexpr Real npvTolerance = 1.0e-11;

        // The bootstrap solves each discount factor to 1e-12, and a quote moves by the discount
        // factor's error over the annuity, which is about one on the 1Y swap and larger beyond.
        // The largest residual seen is 4.9e-14.
        constexpr Rate quoteTolerance = 1.0e-11;

        Size calculatedSwaps(const SwapPortfolio& swaps) {
            Size calculated = 0;
            for (const auto& swap : swaps) {
                calculated += swap->isCalculated() ? 1 : 0;
            }
            return calculated;
        }

        // The payer swap in discount factors alone, without coupon pricer or engine: projected
        // and discounted on one curve, the par floating leg telescopes to
        // N * (D(start) - D(end)), and the fixed leg is K * N * sum(tau_i * D(t_i)) with tau_i on
        // Thirty360(BondBasis).
        Real replicatedNpv(const VanillaSwap& swap,
                           const YieldTermStructure& curve,
                           const SwapPortfolioData& data) {
            const auto dayCounter = Thirty360(Thirty360::BondBasis);
            Real annuity = 0.0;
            for (const auto& cashFlow : swap.fixedLeg()) {
                const auto coupon = ext::dynamic_pointer_cast<FixedRateCoupon>(cashFlow);
                BOOST_REQUIRE(coupon != nullptr);
                annuity +=
                    dayCounter.yearFraction(coupon->accrualStartDate(), coupon->accrualEndDate()) *
                    curve.discount(coupon->date());
            }
            const auto floating =
                curve.discount(swap.startDate()) - curve.discount(swap.maturityDate());
            return data.nominal * (floating - (data.fixedRate * annuity));
        }
    }

    BOOST_FIXTURE_TEST_SUITE(RkeQLExtTestSuite, TestSuiteFixture)

    BOOST_AUTO_TEST_SUITE(SwapPortfolioTests)

    BOOST_AUTO_TEST_CASE(testProductionPortfolioSize) { // NOLINT(misc-use-internal-linkage): the
                                                        // struct is the macro's
        BOOST_TEST_MESSAGE("The production swap portfolio has 16,380 floating and 8,190 fixed "
                           "coupons");
        const auto data = SwapPortfolioData();
        const auto market = makeSwapMarket(data);
        BOOST_CHECK_EQUAL(buildAndDestroySwaps(data, market, productionSwaps), 16380 + 8190);
    }

    BOOST_AUTO_TEST_CASE(testRelinkReachesEverySwap) { // NOLINT(misc-use-internal-linkage): the
                                                       // struct is the macro's
        BOOST_TEST_MESSAGE("Relinking the curve invalidates every swap of the portfolio");
        const auto data = SwapPortfolioData();
        auto market = makeSwapMarket(data);
        const auto swaps = makeSwaps(data, market, oneOfEach);

        const auto shifted = relinkAndReprice(market, swaps);
        BOOST_CHECK_EQUAL(calculatedSwaps(swaps), swaps.size());
        BOOST_CHECK(market.handle.currentLink() == market.shiftedCurve);

        relinkCurve(market);
        BOOST_CHECK_EQUAL(calculatedSwaps(swaps), 0);
        BOOST_CHECK(market.handle.currentLink() == market.curve);

        // Two relinks return to the shifted curve and to the same double.
        relinkCurve(market);
        static_cast<void>(relinkAndReprice(market, swaps));
        BOOST_CHECK_EQUAL(relinkAndReprice(market, swaps), shifted);
    }

    BOOST_AUTO_TEST_CASE(
        testSwapsReplicateInDiscountFactors) { // NOLINT(misc-use-internal-linkage):
                                               // the struct is the macro's
        BOOST_TEST_MESSAGE("Every swap of the portfolio reprices from discount factors on both "
                           "curves");
        const auto data = SwapPortfolioData();
        auto market = makeSwapMarket(data);
        const auto swaps = makeSwaps(data, market, oneOfEach);

        for (Size relinks = 0; relinks < 2; ++relinks) {
            static_cast<void>(relinkAndReprice(market, swaps));
            for (const auto& swap : swaps) {
                const auto residual =
                    swap->NPV() - replicatedNpv(*swap, *market.handle.currentLink(), data);
                BOOST_CHECK_SMALL(residual, npvTolerance);
            }
        }
    }

    BOOST_AUTO_TEST_CASE(
        testBootstrappedCurveRepricesQuotes) { // NOLINT(misc-use-internal-linkage):
                                               // the struct is the macro's
        BOOST_TEST_MESSAGE("The bootstrapped curve reprices the swap quotes it was built on");
        const auto data = SwapPortfolioData();
        const auto market = makeSwapMarket(data);
        const auto curve = Handle<YieldTermStructure>(makeBootstrappedCurve(data, market));
        const auto index = market.index->clone(curve);

        for (Integer maturity = 1; maturity <= data.longestMaturity; ++maturity) {
            const ext::shared_ptr<VanillaSwap> swap =
                MakeVanillaSwap(Period(maturity, Years), index)
                    .withFixedRate(data.fixedRate)
                    .withFixedLegTenor(Period(1, Years))
                    .withFixedLegCalendar(TARGET())
                    .withFixedLegConvention(ModifiedFollowing)
                    .withFixedLegTerminationDateConvention(ModifiedFollowing)
                    .withFixedLegDayCount(Thirty360(Thirty360::BondBasis))
                    .withAtParCoupons()
                    .withDiscountingTermStructure(curve);
            const auto residual = swap->fairRate() - data.swapQuote(maturity);
            BOOST_CHECK_SMALL(residual, quoteTolerance);
        }
        BOOST_CHECK_EQUAL(bootstrapAndDestroyCurve(data, market),
                          curve->discount(curve->maxDate()));
    }

    BOOST_AUTO_TEST_SUITE_END()

    BOOST_AUTO_TEST_SUITE_END()
}
