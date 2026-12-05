#include "bond.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ypx {

namespace {
const double kRedemptionPer100 = 100.0;
const double kLowestAnnualYield = -0.5;    // supported annual yield range: [-50%, +1000%]
const double kHighestAnnualYield = 10.0;
}  // namespace

Bond::Bond(const BondTerms& terms, const Calendar& calendar)
    : terms_(terms), schedule_(buildSchedule(terms, calendar)) {}

void Bond::requireValidSettlement(Date settlement) const {
    if (settlement < terms_.issue) throw std::invalid_argument("settlement before issue date");
    if (settlement >= terms_.maturity) throw std::invalid_argument("settlement on or after maturity");
}

Bond::SettlementView Bond::buildView(Date settlement) const {
    requireValidSettlement(settlement);
    SettlementView view;

    if (terms_.frequency == 0) {
        const DayCount convention =
            terms_.dayCount == DayCount::ActActIcma ? DayCount::ActActIsda : terms_.dayCount;
        const double years = yearFraction(convention, settlement, terms_.maturity, settlement, terms_.maturity, 1);
        view.compoundingFrequency = 1.0;
        view.accruedInterest = 0.0;
        view.flows.push_back({kRedemptionPer100, years});
        return view;
    }

    const std::vector<CouponPeriod>& periods = schedule_.periods;
    size_t currentIndex = 0;
    while (periods[currentIndex].accrualEnd <= settlement) ++currentIndex;  // exists: settlement < maturity
    const CouponPeriod& current = periods[currentIndex];

    const double elapsed = yearFraction(terms_.dayCount, current.accrualStart, settlement,
                                        current.referenceStart, current.referenceEnd, terms_.frequency);
    const double total = yearFraction(terms_.dayCount, current.accrualStart, current.accrualEnd,
                                      current.referenceStart, current.referenceEnd, terms_.frequency);
    double elapsedFraction;
    if (total > 0.0) {
        elapsedFraction = elapsed / total;
    } else {
        elapsedFraction = static_cast<double>(settlement.daysSince(current.accrualStart)) /
                          current.accrualEnd.daysSince(current.accrualStart);
    }
    elapsedFraction = std::min(1.0, std::max(0.0, elapsedFraction));

    view.compoundingFrequency = terms_.frequency;
    view.accruedInterest = current.couponAmount * elapsedFraction;
    const double firstPeriodRemaining = 1.0 - elapsedFraction;
    view.flows.reserve(periods.size() - currentIndex);
    for (size_t index = currentIndex; index < periods.size(); ++index) {
        double amount = periods[index].couponAmount;
        if (index + 1 == periods.size()) amount += kRedemptionPer100;
        view.flows.push_back({amount, firstPeriodRemaining + static_cast<double>(index - currentIndex)});
    }
    return view;
}

double Bond::dirtyPriceAt(const SettlementView& view, double periodicYield) {
    const double logGrowth = std::log1p(periodicYield);
    double presentValue = 0.0;
    for (const Flow& flow : view.flows) presentValue += flow.amount * std::exp(-flow.periodsFromSettlement * logGrowth);
    return presentValue;
}

double Bond::solvePeriodicYield(const SettlementView& view, double targetDirtyPrice) {
    if (!(targetDirtyPrice > 0.0) || !std::isfinite(targetDirtyPrice))
        throw std::invalid_argument("price must be positive and finite");

    double lowBound = kLowestAnnualYield / view.compoundingFrequency;
    double highBound = kHighestAnnualYield / view.compoundingFrequency;
    // Price is strictly decreasing in yield, so the bracket test is exact.
    if (targetDirtyPrice > dirtyPriceAt(view, lowBound) || targetDirtyPrice < dirtyPriceAt(view, highBound))
        throw std::invalid_argument("price outside solvable yield range");

    // Safeguarded Newton on ln(price): ln P is close to linear in ln(1+x), so convergence is fast
    // even for 30-year monthly bonds (Newton on raw price crawls there: ~1/t progress per step).
    const double logTarget = std::log(targetDirtyPrice);
    double candidate = std::min(highBound, std::max(lowBound, 0.05 / view.compoundingFrequency));
    for (int iteration = 0; iteration < 200; ++iteration) {
        const double logGrowth = std::log1p(candidate);
        double presentValue = 0.0;
        double slope = 0.0;  // d(price)/d(periodic yield)
        for (const Flow& flow : view.flows) {
            const double discounted = flow.amount * std::exp(-flow.periodsFromSettlement * logGrowth);
            presentValue += discounted;
            slope -= flow.periodsFromSettlement * discounted / (1.0 + candidate);
        }
        const double logError = std::log(presentValue) - logTarget;
        if (std::fabs(logError) <= 1e-15) return candidate;
        if (logError > 0.0) lowBound = candidate; else highBound = candidate;

        double next = candidate - logError * presentValue / slope;
        const bool outsideBracket = !(next > lowBound && next < highBound) || !std::isfinite(next);
        if (outsideBracket) next = 0.5 * (lowBound + highBound);  // bisection fallback keeps the bracket valid
        if (next == candidate || highBound - lowBound < 1e-17) return next;
        candidate = next;
    }
    throw std::runtime_error("yield solver failed to converge");
}

PricingResult Bond::analyticsAt(const SettlementView& view, double periodicYield) {
    const double logGrowth = std::log1p(periodicYield);
    const double frequency = view.compoundingFrequency;
    double dirty = 0.0, timeWeighted = 0.0, convexityNumerator = 0.0;
    for (const Flow& flow : view.flows) {
        const double presentValue = flow.amount * std::exp(-flow.periodsFromSettlement * logGrowth);
        dirty += presentValue;
        timeWeighted += flow.periodsFromSettlement * presentValue;
        convexityNumerator += flow.periodsFromSettlement * (flow.periodsFromSettlement + 1.0) * presentValue;
    }
    PricingResult result;
    result.dirtyPrice = dirty;
    result.accruedInterest = view.accruedInterest;
    result.cleanPrice = dirty - view.accruedInterest;
    result.yield = periodicYield * frequency;
    result.macaulayDuration = timeWeighted / dirty / frequency;
    result.modifiedDuration = result.macaulayDuration / (1.0 + periodicYield);
    result.convexity = convexityNumerator / dirty / ((1.0 + periodicYield) * (1.0 + periodicYield)) / (frequency * frequency);
    result.dv01 = result.modifiedDuration * dirty * 1e-4;
    result.priceYieldElasticity = -result.modifiedDuration * result.yield;
    return result;
}

double Bond::accruedInterest(Date settlement) const { return buildView(settlement).accruedInterest; }

PricingResult Bond::priceFromYield(Date settlement, double yield) const {
    const SettlementView view = buildView(settlement);
    const double periodicYield = yield / view.compoundingFrequency;
    if (!(yield >= kLowestAnnualYield && yield <= kHighestAnnualYield))
        throw std::invalid_argument("yield outside supported range");
    return analyticsAt(view, periodicYield);
}

PricingResult Bond::priceFromCleanPrice(Date settlement, double cleanPrice) const {
    const SettlementView view = buildView(settlement);
    const double periodicYield = solvePeriodicYield(view, cleanPrice + view.accruedInterest);
    return analyticsAt(view, periodicYield);
}

double Bond::dirtyPriceFromCurve(Date settlement, const DiscountCurve& curve, double zSpread) const {
    const double settlementDiscount = curve.discountFactor(settlement);
    double presentValue = 0.0;
    for (const CouponPeriod& period : schedule_.periods) {
        if (period.accrualEnd <= settlement) continue;
        double amount = period.couponAmount;
        if (&period == &schedule_.periods.back()) amount += kRedemptionPer100;
        const double yearsToPayment = std::max(0, period.paymentDate.daysSince(settlement)) / 365.0;
        presentValue += amount * curve.discountFactor(period.paymentDate) / settlementDiscount *
                        std::exp(-zSpread * yearsToPayment);
    }
    return presentValue;
}

double Bond::cleanPriceFromCurve(Date settlement, const DiscountCurve& curve, double zSpread) const {
    const SettlementView view = buildView(settlement);
    return dirtyPriceFromCurve(settlement, curve, zSpread) - view.accruedInterest;
}

double Bond::zSpreadFromCleanPrice(Date settlement, const DiscountCurve& curve, double cleanPrice) const {
    const SettlementView view = buildView(settlement);
    const double targetDirty = cleanPrice + view.accruedInterest;
    double lowSpread = -0.5, highSpread = 5.0;  // price decreasing in spread
    if (targetDirty > dirtyPriceFromCurve(settlement, curve, lowSpread) ||
        targetDirty < dirtyPriceFromCurve(settlement, curve, highSpread))
        throw std::invalid_argument("price outside solvable z-spread range");
    for (int iteration = 0; iteration < 200; ++iteration) {
        const double middle = 0.5 * (lowSpread + highSpread);
        if (dirtyPriceFromCurve(settlement, curve, middle) > targetDirty) lowSpread = middle; else highSpread = middle;
        if (highSpread - lowSpread < 1e-15) break;
    }
    return 0.5 * (lowSpread + highSpread);
}

}  // namespace ypx
