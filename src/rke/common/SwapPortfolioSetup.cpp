// SPDX-FileCopyrightText: 2026 Ralf Konrad Eckel
// SPDX-License-Identifier: MIT

#include "SwapPortfolioSetup.hpp"
#include "MarketData.hpp"
#include <ql/indexes/ibor/euribor.hpp>
#include <ql/instruments/makevanillaswap.hpp>
#include <ql/math/interpolations/loginterpolation.hpp>
#include <ql/quotes/simplequote.hpp>
#include <ql/settings.hpp>
#include <ql/termstructures/yield/piecewiseyieldcurve.hpp>
#include <ql/termstructures/yield/ratehelpers.hpp>
#include <ql/termstructures/yield/zerocurve.hpp>
#include <ql/time/calendars/nullcalendar.hpp>
#include <ql/time/calendars/target.hpp>
#include <ql/time/daycounters/actual365fixed.hpp>
#include <ql/time/daycounters/thirty360.hpp>
#include <ql/utilities/null.hpp>

using namespace QuantLib;

namespace RKE::Common {
    namespace {
        ext::shared_ptr<YieldTermStructure> makeCurve(const SwapPortfolioData& data, Spread shift) {
            const auto today = evaluationDate();
            auto dates = std::vector<Date>{today};
            for (const auto& tenor : data.curveTenors) {
                dates.push_back(today + tenor);
            }
            auto rates = data.zeroRates;
            for (auto& rate : rates) {
                rate += shift;
            }
            return ext::make_shared<ZeroCurve>(dates, rates, Actual365Fixed(), NullCalendar());
        }

        Handle<Quote> makeQuote(Rate rate) {
            return Handle<Quote>(ext::make_shared<SimpleQuote>(rate));
        }
    }

    SwapMarket makeSwapMarket(const SwapPortfolioData& data) {
        Settings::instance().evaluationDate() = evaluationDate();

        const auto curve = makeCurve(data, 0.0);
        const auto handle = RelinkableHandle<YieldTermStructure>(curve);
        return {
            curve,
            makeCurve(data, data.shift),
            handle,
            ext::make_shared<Euribor6M>(handle),
        };
    }

    SwapPortfolio makeSwaps(const SwapPortfolioData& data, const SwapMarket& market, Size swaps) {
        auto portfolio = SwapPortfolio();
        portfolio.reserve(swaps);
        for (Size i = 0; i < swaps; ++i) {
            const auto maturity =
                static_cast<Integer>(i % static_cast<Size>(data.longestMaturity)) + 1;
            portfolio.push_back(MakeVanillaSwap(Period(maturity, Years), market.index)
                                    .withType(Swap::Payer)
                                    .withNominal(data.nominal)
                                    .withFixedRate(data.fixedRate)
                                    .withFixedLegTenor(Period(1, Years))
                                    .withFixedLegCalendar(TARGET())
                                    .withFixedLegConvention(ModifiedFollowing)
                                    .withFixedLegTerminationDateConvention(ModifiedFollowing)
                                    .withFixedLegDayCount(Thirty360(Thirty360::BondBasis))
                                    .withAtParCoupons()
                                    .withDiscountingTermStructure(market.handle));
        }
        return portfolio;
    }

    ext::shared_ptr<YieldTermStructure> makeBootstrappedCurve(const SwapPortfolioData& data,
                                                              const SwapMarket& market) {
        auto helpers = std::vector<ext::shared_ptr<RateHelper>>();
        helpers.emplace_back(
            ext::make_shared<DepositRateHelper>(makeQuote(data.depositQuote), market.index));
        for (Integer maturity = 1; maturity <= data.longestMaturity; ++maturity) {
            // The arguments up to the last keep their defaults; the last is useIndexedCoupons.
            helpers.emplace_back(ext::make_shared<SwapRateHelper>(
                makeQuote(data.swapQuote(maturity)), Period(maturity, Years), TARGET(), Annual,
                ModifiedFollowing, Thirty360(Thirty360::BondBasis), market.index, Handle<Quote>(),
                Period(0, Days), Handle<YieldTermStructure>(), Null<Natural>(),
                Pillar::LastRelevantDate, Date(), false, false));
        }
        return ext::make_shared<PiecewiseYieldCurve<Discount, LogLinear>>(evaluationDate(), helpers,
                                                                          Actual365Fixed());
    }

    Size buildAndDestroySwaps(const SwapPortfolioData& data, const SwapMarket& market, Size swaps) {
        const auto portfolio = makeSwaps(data, market, swaps);
        Size coupons = 0;
        for (const auto& swap : portfolio) {
            coupons += swap->fixedLeg().size() + swap->floatingLeg().size();
        }
        return coupons;
    }

    void relinkCurve(SwapMarket& market) {
        market.handle.linkTo(market.handle.currentLink() == market.curve ? market.shiftedCurve :
                                                                           market.curve);
    }

    Real relinkAndReprice(SwapMarket& market, const SwapPortfolio& swaps) {
        relinkCurve(market);
        Real npv = 0.0;
        for (const auto& swap : swaps) {
            npv += swap->NPV();
        }
        return npv;
    }

    DiscountFactor bootstrapAndDestroyCurve(const SwapPortfolioData& data,
                                            const SwapMarket& market) {
        const auto curve = makeBootstrappedCurve(data, market);
        return curve->discount(curve->maxDate());
    }
}
