// Dependency-free test suite: unit, edge-case and invariant tests for the pricing engine.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

#include "batch.hpp"
#include "elasticity.hpp"

using namespace ypx;

static int g_checkCount = 0;
static int g_failureCount = 0;

#define CHECK(condition)                                                                   \
    do {                                                                                   \
        ++g_checkCount;                                                                    \
        if (!(condition)) { ++g_failureCount; std::printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #condition); } \
    } while (0)
#define CHECK_NEAR(actual, expected, tolerance)                                            \
    do {                                                                                   \
        ++g_checkCount;                                                                    \
        const double actualValue = (actual), expectedValue = (expected);                  \
        if (!(std::fabs(actualValue - expectedValue) <= (tolerance))) {                    \
            ++g_failureCount;                                                              \
            std::printf("  FAIL %s:%d  %s = %.12g, expected %.12g (tol %g)\n", __FILE__, __LINE__, #actual, actualValue, expectedValue, (double)(tolerance)); \
        }                                                                                  \
    } while (0)
#define CHECK_THROWS(expression)                                                           \
    do {                                                                                   \
        ++g_checkCount;                                                                    \
        bool threw = false;                                                                \
        try { (void)(expression); } catch (const std::exception&) { threw = true; }       \
        if (!threw) { ++g_failureCount; std::printf("  FAIL %s:%d  expected exception: %s\n", __FILE__, __LINE__, #expression); } \
    } while (0)

struct SplitMix64 {
    uint64_t state;
    uint64_t next() {
        state += 0x9E3779B97F4A7C15ULL;
        uint64_t mixed = state;
        mixed = (mixed ^ (mixed >> 30)) * 0xBF58476D1CE4E5B9ULL;
        mixed = (mixed ^ (mixed >> 27)) * 0x94D049BB133111EBULL;
        return mixed ^ (mixed >> 31);
    }
    double uniform(double low, double high) { return low + (high - low) * ((next() >> 11) * (1.0 / 9007199254740992.0)); }
    int integerBelow(int bound) { return static_cast<int>(next() % static_cast<uint64_t>(bound)); }
};

static Date day(const char* iso) { return Date::parseIso(iso); }

static BondTerms makeTerms(const char* issue, const char* maturity, double couponPercent, int frequency,
                           DayCount dayCount, BusinessDayConvention convention = BusinessDayConvention::None) {
    BondTerms terms;
    terms.id = "T";
    terms.issue = day(issue);
    terms.maturity = day(maturity);
    terms.couponRate = couponPercent / 100.0;
    terms.frequency = frequency;
    terms.dayCount = dayCount;
    terms.businessDayConvention = convention;
    return terms;
}

static BondTerms randomTerms(SplitMix64& random, Date& settlement) {
    static const int frequencies[] = {1, 2, 2, 4, 12, 0};
    static const DayCount dayCounts[] = {DayCount::Thirty360, DayCount::ThirtyE360, DayCount::Act360,
                                         DayCount::Act365Fixed, DayCount::ActActIsda, DayCount::ActActIcma};
    static const BusinessDayConvention conventions[] = {BusinessDayConvention::None, BusinessDayConvention::Following,
                                                        BusinessDayConvention::ModifiedFollowing, BusinessDayConvention::Preceding};
    BondTerms terms;
    terms.id = "F";
    terms.issue = Date::fromCivil(2005, 1, 1).addDays(random.integerBelow(365 * 20));
    const int tenorDays = 200 + random.integerBelow(365 * 30);
    terms.maturity = terms.issue.addDays(tenorDays);
    terms.couponRate = random.uniform(0.0, 0.12);
    terms.frequency = frequencies[random.integerBelow(6)];
    terms.dayCount = dayCounts[random.integerBelow(6)];
    terms.businessDayConvention = conventions[random.integerBelow(4)];
    settlement = terms.issue.addDays(random.integerBelow(tenorDays));
    return terms;
}

// ---------------------------------------------------------------- dates & calendars
static void testDates() {
    std::printf("[dates]\n");
    int previousWeekday = -1;
    for (int serial = static_cast<int>(daysFromCivil(1900, 1, 1)); serial <= static_cast<int>(daysFromCivil(2300, 12, 31)); ++serial) {
        const Date date = Date::fromSerial(serial);
        const CivilDate parts = date.civil();
        if (Date::fromCivil(parts.year, parts.month, parts.day).serial() != serial) { CHECK(false); break; }
        if (previousWeekday >= 0 && date.weekday() != (previousWeekday + 1) % 7) { CHECK(false); break; }
        previousWeekday = date.weekday();
    }
    CHECK(true);
    CHECK(day("2000-01-01").weekday() == 6);
    CHECK(day("2026-12-06").weekday() == 0);
    CHECK(day("2026-01-31").weekday() == 6);
    CHECK(day("2027-01-31").addMonths(1, false) == day("2027-02-28"));
    CHECK(day("2028-01-31").addMonths(1, true) == day("2028-02-29"));
    CHECK(day("2027-02-28").addMonths(1, true) == day("2027-03-31"));
    CHECK(day("2027-02-28").addMonths(1, false) == day("2027-03-28"));
    CHECK(day("2000-01-31").addMonths(-1, true) == day("1999-12-31"));
    CHECK(day("2024-02-29").addMonths(12, false) == day("2025-02-28"));
    CHECK_THROWS(Date::parseIso("2023-02-29"));
    CHECK_THROWS(Date::parseIso("2024-13-01"));
    CHECK_THROWS(Date::parseIso("24-01-01"));
    CHECK_THROWS(Date::parseIso("2024/01/01"));
    CHECK_THROWS(Date::parseIso("2024-0a-01"));
    CHECK(Date::parseIso("2024-02-29").toIso() == "2024-02-29");

    Calendar calendar;
    CHECK(calendar.adjust(day("2026-12-05"), BusinessDayConvention::Following) == day("2026-12-07"));
    CHECK(calendar.adjust(day("2026-12-05"), BusinessDayConvention::Preceding) == day("2026-12-04"));
    CHECK(calendar.adjust(day("2026-01-31"), BusinessDayConvention::Following) == day("2026-02-02"));
    CHECK(calendar.adjust(day("2026-01-31"), BusinessDayConvention::ModifiedFollowing) == day("2026-01-30"));
    CHECK(calendar.adjust(day("2026-12-05"), BusinessDayConvention::None) == day("2026-12-05"));
    calendar.addHoliday(day("2026-01-30"));
    CHECK(calendar.adjust(day("2026-01-31"), BusinessDayConvention::ModifiedFollowing) == day("2026-01-29"));
}

static void testDayCounts() {
    std::printf("[day counts]\n");
    const Date unused = day("2000-01-01");
    CHECK_NEAR(yearFraction(DayCount::ActActIsda, day("2003-11-01"), day("2004-05-01"), unused, unused, 2),
               61.0 / 365.0 + 121.0 / 366.0, 1e-15);
    CHECK_NEAR(yearFraction(DayCount::Thirty360, day("2007-01-31"), day("2007-03-31"), unused, unused, 2), 60.0 / 360.0, 1e-15);
    CHECK_NEAR(yearFraction(DayCount::ThirtyE360, day("2007-01-30"), day("2007-03-31"), unused, unused, 2), 60.0 / 360.0, 1e-15);
    CHECK_NEAR(yearFraction(DayCount::Thirty360, day("2007-01-15"), day("2007-01-31"), unused, unused, 2), 16.0 / 360.0, 1e-15);
    CHECK_NEAR(yearFraction(DayCount::Act360, day("2007-01-01"), day("2008-01-01"), unused, unused, 2), 365.0 / 360.0, 1e-15);
    CHECK_NEAR(yearFraction(DayCount::Act365Fixed, day("2008-01-01"), day("2009-01-01"), unused, unused, 2), 366.0 / 365.0, 1e-15);
    CHECK_NEAR(yearFraction(DayCount::ActActIcma, day("2026-02-10"), day("2026-02-28"), day("2025-08-31"), day("2026-02-28"), 2),
               18.0 / (2.0 * 181.0), 1e-15);
    CHECK_NEAR(yearFraction(DayCount::Act360, day("2007-02-01"), day("2007-01-01"), unused, unused, 2), -31.0 / 360.0, 1e-15);
    CHECK_THROWS(parseDayCount("ACT/999"));
}

// ---------------------------------------------------------------- schedules
static void testSchedule() {
    std::printf("[schedule]\n");
    Calendar calendar;
    const Schedule stubbed = buildSchedule(makeTerms("2026-02-10", "2031-08-31", 9.25, 2, DayCount::ActActIcma), calendar);
    CHECK(stubbed.periods.size() == 12);
    CHECK(!stubbed.periods.front().isRegular);
    CHECK(stubbed.periods.front().accrualStart == day("2026-02-10"));
    CHECK(stubbed.periods.front().accrualEnd == day("2026-02-28"));
    CHECK_NEAR(stubbed.periods.front().couponAmount, 100.0 * 0.0925 * 18.0 / 362.0, 1e-12);
    CHECK_NEAR(stubbed.periods[1].couponAmount, 4.625, 1e-12);
    CHECK(stubbed.periods.back().accrualEnd == day("2031-08-31"));

    // Month-end maturities keep month-end coupon dates (no drift to day 28/30).
    const Schedule monthEnd = buildSchedule(makeTerms("2025-02-28", "2028-02-29", 10.5, 12, DayCount::ThirtyE360), calendar);
    CHECK(monthEnd.periods.size() == 36);
    CHECK(monthEnd.periods[1].accrualStart == day("2025-03-31"));
    CHECK(monthEnd.periods[2].accrualStart == day("2025-04-30"));

    // Zero coupon: one period, no coupon.
    const Schedule zero = buildSchedule(makeTerms("2025-01-01", "2030-01-01", 0, 0, DayCount::ActActIsda), calendar);
    CHECK(zero.periods.size() == 1 && zero.periods[0].couponAmount == 0.0);

    // Structural invariants under fuzz.
    SplitMix64 random{7};
    Calendar weekendOnly;
    int contiguousViolations = 0, businessDayViolations = 0, boundaryViolations = 0, negativeCoupons = 0;
    for (int trial = 0; trial < 20000; ++trial) {
        Date settlement;
        const BondTerms terms = randomTerms(random, settlement);
        const Schedule schedule = buildSchedule(terms, weekendOnly);
        if (schedule.periods.front().accrualStart != terms.issue || schedule.periods.back().accrualEnd != terms.maturity) ++boundaryViolations;
        for (size_t index = 0; index < schedule.periods.size(); ++index) {
            const CouponPeriod& period = schedule.periods[index];
            if (!(period.accrualStart < period.accrualEnd)) ++contiguousViolations;
            if (index > 0 && schedule.periods[index - 1].accrualEnd != period.accrualStart) ++contiguousViolations;
            if (terms.businessDayConvention != BusinessDayConvention::None && !weekendOnly.isBusinessDay(period.paymentDate)) ++businessDayViolations;
            if (!(period.couponAmount >= 0.0)) ++negativeCoupons;
        }
    }
    CHECK(contiguousViolations == 0);
    CHECK(businessDayViolations == 0);
    CHECK(boundaryViolations == 0);
    CHECK(negativeCoupons == 0);
}

// ---------------------------------------------------------------- pricing invariants
static void testPricingKnownValues() {
    std::printf("[pricing: known values]\n");
    Calendar calendar;
    // Textbook: 6% semiannual, 5 years, settle on a coupon date, yield 5%.
    {
        const Bond bond(makeTerms("2021-12-15", "2031-12-15", 6.0, 2, DayCount::Thirty360), calendar);
        const PricingResult result = bond.priceFromYield(day("2026-12-15"), 0.05);
        const double periodicYield = 0.025;
        const double growth = std::pow(1.0 + periodicYield, -10.0);
        const double expected = 3.0 * (1.0 - growth) / periodicYield + 100.0 * growth;
        CHECK_NEAR(result.cleanPrice, expected, 1e-10);
        CHECK_NEAR(result.cleanPrice, 104.3760, 1e-3);
        CHECK_NEAR(result.accruedInterest, 0.0, 1e-12);
    }
    // Accrued interest: 3 of 6 months elapsed on 30/360 => half of a 3.0 coupon... (90/180 of period)
    {
        const Bond bond(makeTerms("2020-06-15", "2030-06-15", 6.0, 2, DayCount::Thirty360), calendar);
        CHECK_NEAR(bond.accruedInterest(day("2026-09-15")), 3.0 * 90.0 / 180.0, 1e-12);
        CHECK_NEAR(bond.accruedInterest(day("2026-06-15")), 0.0, 1e-12);
    }
    // Zero coupon, annual compounding on ACT/ACT: P = 100 / (1+y)^t
    {
        const Bond bond(makeTerms("2025-01-01", "2030-01-01", 0, 0, DayCount::ActActIsda), calendar);
        const PricingResult result = bond.priceFromYield(day("2026-01-01"), 0.07);
        CHECK_NEAR(result.cleanPrice, 100.0 / std::pow(1.07, 4.0), 1e-9);
        CHECK_NEAR(result.macaulayDuration, 4.0, 1e-12);
        CHECK_NEAR(result.accruedInterest, 0.0, 0.0);
    }
}

static void testPricingInvariants() {
    std::printf("[pricing: invariants]\n");
    Calendar calendar;
    // Par invariant: settling on a coupon date with yield == coupon gives price 100 for every
    // convention whose regular periods are exactly 1/frequency of a year.
    const DayCount parConventions[] = {DayCount::Thirty360, DayCount::ThirtyE360, DayCount::ActActIcma};
    for (DayCount convention : parConventions) {
        for (int frequency : {1, 2, 4, 12}) {
            const Bond bond(makeTerms("2016-03-15", "2036-03-15", 6.5, frequency, convention), calendar);
            const PricingResult result = bond.priceFromYield(day("2027-03-15"), 0.065);
            CHECK_NEAR(result.cleanPrice, 100.0, 1e-9);
        }
    }
    SplitMix64 random{11};
    int accruedBoundViolations = 0, dirtyIdentityViolations = 0, zeroYieldViolations = 0, monotonicViolations = 0, finiteViolations = 0;
    double worstRoundTripPrice = 0.0, worstDurationError = 0.0, worstConvexityError = 0.0;
    for (int trial = 0; trial < 20000; ++trial) {
        Date settlement;
        const BondTerms terms = randomTerms(random, settlement);
        const Bond bond(terms, calendar);
        const double yield = random.uniform(0.001, 0.15);
        const PricingResult priced = bond.priceFromYield(settlement, yield);

        if (!(std::isfinite(priced.cleanPrice) && std::isfinite(priced.modifiedDuration) && std::isfinite(priced.convexity) && priced.cleanPrice > -50.0)) ++finiteViolations;
        if (std::fabs(priced.cleanPrice + priced.accruedInterest - priced.dirtyPrice) > 1e-12) ++dirtyIdentityViolations;
        double largestCoupon = 0.0;
        for (const CouponPeriod& period : bond.schedule().periods) largestCoupon = std::max(largestCoupon, period.couponAmount);
        if (priced.accruedInterest < -1e-12 || priced.accruedInterest > largestCoupon + 1e-9) ++accruedBoundViolations;

        // Round trip price -> yield -> price.
        const PricingResult solved = bond.priceFromCleanPrice(settlement, priced.cleanPrice);
        const PricingResult repriced = bond.priceFromYield(settlement, solved.yield);
        worstRoundTripPrice = std::max(worstRoundTripPrice, std::fabs(repriced.cleanPrice - priced.cleanPrice));

        // Price strictly decreasing in yield.
        if (!(bond.priceFromYield(settlement, yield + 1e-4).dirtyPrice < priced.dirtyPrice)) ++monotonicViolations;

        // Zero yield: price equals the sum of remaining cash flows.
        double remainingCash = 0.0;
        for (const CouponPeriod& period : bond.schedule().periods)
            if (period.accrualEnd > settlement) remainingCash += period.couponAmount;
        remainingCash += 100.0;
        if (std::fabs(bond.priceFromYield(settlement, 0.0).dirtyPrice - remainingCash) > 1e-9) ++zeroYieldViolations;

        // Analytic sensitivities vs finite differences of the pricer itself.
        const double bump = 1e-5;
        const double upPrice = bond.priceFromYield(settlement, yield + bump).dirtyPrice;
        const double downPrice = bond.priceFromYield(settlement, yield - bump).dirtyPrice;
        const double numericDuration = -(upPrice - downPrice) / (2.0 * bump * priced.dirtyPrice);
        worstDurationError = std::max(worstDurationError, std::fabs(numericDuration - priced.modifiedDuration) / priced.modifiedDuration);
        const double wideBump = 1e-4;
        const double up = bond.priceFromYield(settlement, yield + wideBump).dirtyPrice;
        const double down = bond.priceFromYield(settlement, yield - wideBump).dirtyPrice;
        const double numericConvexity = (up + down - 2.0 * priced.dirtyPrice) / (wideBump * wideBump * priced.dirtyPrice);
        worstConvexityError = std::max(worstConvexityError, std::fabs(numericConvexity - priced.convexity) / priced.convexity);
        CHECK_NEAR(priced.priceYieldElasticity, -priced.modifiedDuration * priced.yield, 1e-15);
    }
    CHECK(finiteViolations == 0);
    CHECK(dirtyIdentityViolations == 0);
    CHECK(accruedBoundViolations == 0);
    CHECK(monotonicViolations == 0);
    CHECK(zeroYieldViolations == 0);
    CHECK(worstRoundTripPrice < 1e-9);
    CHECK(worstDurationError < 1e-6);
    CHECK(worstConvexityError < 1e-4);
    std::printf("  worst price round-trip error %.3e, duration error %.3e, convexity error %.3e\n", worstRoundTripPrice, worstDurationError, worstConvexityError);
}

static void testEdgeCasesAndRejections() {
    std::printf("[edge cases / rejection]\n");
    Calendar calendar;
    const Bond bond(makeTerms("2024-01-15", "2034-01-15", 5.0, 2, DayCount::Thirty360), calendar);
    CHECK_THROWS(bond.priceFromYield(day("2034-01-15"), 0.05));   // settle at maturity
    CHECK_THROWS(bond.priceFromYield(day("2035-01-15"), 0.05));   // after maturity
    CHECK_THROWS(bond.priceFromYield(day("2023-01-15"), 0.05));   // before issue
    CHECK_THROWS(bond.priceFromYield(day("2026-01-15"), -5.0));   // yield below -100%/f
    CHECK_THROWS(bond.priceFromYield(day("2026-01-15"), 1e9));
    CHECK_THROWS(bond.priceFromCleanPrice(day("2026-01-15"), 0.0));
    CHECK_THROWS(bond.priceFromCleanPrice(day("2026-01-15"), -5.0));
    CHECK_THROWS(bond.priceFromCleanPrice(day("2026-01-15"), 1e9));
    CHECK_THROWS(bond.priceFromCleanPrice(day("2026-01-15"), std::nan("")));
    CHECK_THROWS(Bond(makeTerms("2024-01-15", "2024-01-15", 5.0, 2, DayCount::Thirty360), calendar));
    CHECK_THROWS(Bond(makeTerms("2024-01-15", "2023-01-15", 5.0, 2, DayCount::Thirty360), calendar));
    CHECK_THROWS(Bond(makeTerms("2024-01-15", "2030-01-15", 5.0, 5, DayCount::Thirty360), calendar));
    CHECK_THROWS(Bond(makeTerms("2024-01-15", "2030-01-15", -1.0, 2, DayCount::Thirty360), calendar));
    CHECK_THROWS(Bond(makeTerms("2024-01-15", "2030-01-15", 150.0, 2, DayCount::Thirty360), calendar));
    CHECK_THROWS(Bond(makeTerms("1950-01-15", "2100-01-15", 5.0, 2, DayCount::Thirty360), calendar));  // > 100y

    // Negative yields are legal and consistent.
    const PricingResult negative = bond.priceFromYield(day("2026-01-15"), -0.0035);
    CHECK(negative.cleanPrice > 100.0 - 1e-9 && std::isfinite(negative.cleanPrice));
    CHECK_NEAR(bond.priceFromCleanPrice(day("2026-01-15"), negative.cleanPrice).yield, -0.0035, 1e-12);

    // Settlement exactly on a coupon date: accrued is zero, previous coupon already paid.
    CHECK_NEAR(bond.accruedInterest(day("2026-07-15")), 0.0, 1e-12);
    // Day before a coupon date: accrued is almost the full coupon.
    CHECK_NEAR(bond.accruedInterest(day("2026-07-14")), 2.5 * 179.0 / 180.0, 1e-12);

    // Leap-day maturity, month-end schedules and weekend payment dates all price cleanly.
    const Bond leapDay(makeTerms("2024-02-29", "2028-02-29", 4.0, 2, DayCount::ActActIsda, BusinessDayConvention::ModifiedFollowing), calendar);
    CHECK(std::isfinite(leapDay.priceFromYield(day("2026-12-04"), 0.04).cleanPrice));
    // Extreme but representable yields do not produce NaN.
    const PricingResult extreme = bond.priceFromYield(day("2026-01-15"), 5.0);
    CHECK(std::isfinite(extreme.cleanPrice) && extreme.cleanPrice > 0.0);
    CHECK_NEAR(bond.priceFromCleanPrice(day("2026-01-15"), extreme.cleanPrice).yield, 5.0, 1e-6);
}

// ---------------------------------------------------------------- market data / curve
static void testCurve() {
    std::printf("[curve]\n");
    Calendar calendar;
    const Date valuation = day("2026-12-04");
    const DiscountCurve flatCurve(valuation, {{day("2027-12-04"), 0.05}, {day("2036-12-04"), 0.05}});
    const Bond zero(makeTerms("2026-12-04", "2029-12-04", 0, 0, DayCount::ActActIsda), calendar);
    const double years = day("2029-12-04").daysSince(valuation) / 365.0;
    CHECK_NEAR(zero.cleanPriceFromCurve(valuation, flatCurve, 0.0), 100.0 * std::exp(-0.05 * years), 1e-10);
    CHECK_NEAR(flatCurve.discountFactor(valuation), 1.0, 0.0);
    CHECK_NEAR(flatCurve.discountFactor(day("2050-12-04")), std::exp(-0.05 * day("2050-12-04").daysSince(valuation) / 365.0), 1e-12);

    const Bond coupon(makeTerms("2024-12-04", "2031-12-04", 6.0, 2, DayCount::Thirty360), calendar);
    double manualPresentValue = 0.0;
    for (const CouponPeriod& period : coupon.schedule().periods) {
        if (period.accrualEnd <= valuation) continue;
        const double amount = period.couponAmount + (&period == &coupon.schedule().periods.back() ? 100.0 : 0.0);
        manualPresentValue += amount * std::exp(-0.05 * period.paymentDate.daysSince(valuation) / 365.0);
    }
    CHECK_NEAR(coupon.cleanPriceFromCurve(valuation, flatCurve, 0.0), manualPresentValue - coupon.accruedInterest(valuation), 1e-10);

    const double spread = 0.0123;
    const double spreadPrice = coupon.cleanPriceFromCurve(valuation, flatCurve, spread);
    CHECK(spreadPrice < coupon.cleanPriceFromCurve(valuation, flatCurve, 0.0));
    CHECK_NEAR(coupon.zSpreadFromCleanPrice(valuation, flatCurve, spreadPrice), spread, 1e-12);
    CHECK_NEAR(coupon.zSpreadFromCleanPrice(valuation, flatCurve, coupon.cleanPriceFromCurve(valuation, flatCurve, 0.0)), 0.0, 1e-12);
    CHECK_THROWS(coupon.zSpreadFromCleanPrice(valuation, flatCurve, 1e7));

    CHECK_THROWS(DiscountCurve(valuation, {}));
    CHECK_THROWS(DiscountCurve(valuation, {{day("2027-12-04"), 0.05}, {day("2027-12-04"), 0.05}}));
    CHECK_THROWS(DiscountCurve(valuation, {{day("2026-01-01"), 0.05}}));
    CHECK_THROWS(DiscountCurve(valuation, {{day("2027-12-04"), 7.0}}));
}

// ---------------------------------------------------------------- elasticity
static void testElasticity() {
    std::printf("[demand elasticity]\n");
    std::vector<DemandObservation> exact;
    for (int step = 0; step < 8; ++step) {
        const double price = 90.0 + 3.0 * step;
        exact.push_back({price, 1000.0 * std::pow(price / 100.0, -2.5)});
    }
    const ElasticityFit fit = fitConstantElasticityDemand(exact);
    CHECK_NEAR(fit.elasticity, -2.5, 1e-9);
    CHECK_NEAR(fit.rSquared, 1.0, 1e-9);
    CHECK_NEAR(profitMaximisingPrice(100.0, fit.elasticity), 100.0 * 2.5 / 1.5, 1e-6);

    std::vector<DemandObservation> noisy = exact;
    for (size_t index = 0; index < noisy.size(); ++index) noisy[index].quantity *= (index % 2 == 0) ? 1.005 : 0.995;
    const ElasticityFit noisyFit = fitConstantElasticityDemand(noisy);
    CHECK(std::fabs(noisyFit.elasticity + 2.5) < 0.3 && noisyFit.rSquared > 0.95 && noisyFit.slopeStandardError > 0.0);

    CHECK_THROWS(fitConstantElasticityDemand({{100, 1}, {101, 2}}));
    CHECK_THROWS(fitConstantElasticityDemand({{100, 1}, {100, 2}, {100, 3}}));
    CHECK_THROWS(fitConstantElasticityDemand({{100, 1}, {101, -2}, {102, 3}}));
    CHECK_THROWS(profitMaximisingPrice(100.0, -0.8));
    CHECK_THROWS(profitMaximisingPrice(-1.0, -2.0));
}

// ---------------------------------------------------------------- batch layer
static std::vector<ParsedRow> parseText(const std::string& text) {
    std::istringstream stream(text);
    return parseRequests(stream);
}

static void testBatch() {
    std::printf("[batch]\n");
    Calendar calendar;
    const std::string text =
        "id,issue,maturity,coupon_pct,frequency,day_count,bdc,settlement,mode,value\n"
        "# comment\n"
        "GOOD,2024-01-15,2034-01-15,5,2,30/360,NONE,2026-01-15,Y,5\n"
        "BADDATE,2024-02-30,2034-01-15,5,2,30/360,NONE,2026-01-15,Y,5\n"
        "BADNUM,2024-01-15,2034-01-15,abc,2,30/360,NONE,2026-01-15,Y,5\n"
        "NAN,2024-01-15,2034-01-15,5,2,30/360,NONE,2026-01-15,Y,nan\n"
        "INF,2024-01-15,2034-01-15,5,2,30/360,NONE,2026-01-15,Y,inf\n"
        "SHORT,2024-01-15,2034-01-15\n"
        "BADMODE,2024-01-15,2034-01-15,5,2,30/360,NONE,2026-01-15,Q,5\n"
        "BADDC,2024-01-15,2034-01-15,5,2,ACT/7,NONE,2026-01-15,Y,5\n"
        "FREQ,2024-01-15,2034-01-15,5,3,30/360,NONE,2026-01-15,Y,5\n"
        "FRACFREQ,2024-01-15,2034-01-15,5,2.5,30/360,NONE,2026-01-15,Y,5\n"
        "MATURED,2020-01-15,2026-01-15,5,2,30/360,NONE,2026-01-15,Y,5\n"
        "HUGEPRICE,2024-01-15,2034-01-15,5,2,30/360,NONE,2026-01-15,P,1e12\n"
        ",2024-01-15,2034-01-15,5,2,30/360,NONE,2026-01-15,Y,5\n";
    const std::vector<ParsedRow> rows = parseText(text);
    CHECK(rows.size() == 13);
    const std::vector<PricingRow> results = priceAll(rows, calendar, nullptr, 1);
    CHECK(results[0].ok);
    for (size_t index = 1; index < results.size(); ++index) CHECK(!results[index].ok && !results[index].error.empty());
    for (const PricingRow& row : results) {
        const std::string line = formatRow(row, false);
        if (row.ok) CHECK(line.find("nan") == std::string::npos && line.find("inf") == std::string::npos);
        size_t commaCount = 0;
        for (char character : line) commaCount += (character == ',');
        CHECK(commaCount == 10);  // fixed column count even for error rows
    }

    // Determinism: byte-identical output for any thread count.
    SplitMix64 random{99};
    std::vector<ParsedRow> book;
    for (int index = 0; index < 3000; ++index) {
        ParsedRow row;
        row.valid = true;
        row.id = "R" + std::to_string(index);
        row.request.terms = randomTerms(random, row.request.settlement);
        row.request.terms.id = row.id;
        row.request.mode = (index % 3 == 0) ? 'P' : 'Y';
        row.request.value = (row.request.mode == 'P') ? random.uniform(60.0, 140.0) : random.uniform(0.005, 0.12);
        book.push_back(row);
    }
    auto render = [&](unsigned threads) {
        std::string joined;
        for (const PricingRow& row : priceAll(book, calendar, nullptr, threads)) joined += formatRow(row, false) + "\n";
        return joined;
    };
    const std::string singleThreaded = render(1);
    CHECK(singleThreaded == render(2));
    CHECK(singleThreaded == render(7));
    CHECK(singleThreaded == render(64));
    CHECK(singleThreaded == render(1));  // repeatable run to run
    size_t errorRows = 0;
    for (const PricingRow& row : priceAll(book, calendar, nullptr, 3)) errorRows += row.ok ? 0 : 1;
    std::printf("  determinism book: %zu rows, %zu rejected (random prices outside solvable range are rejected, not mispriced)\n", book.size(), errorRows);

    std::istringstream holidays("# comment\n2026-12-25\n");
    Calendar withHoliday;
    loadHolidays(holidays, withHoliday);
    CHECK(!withHoliday.isBusinessDay(day("2026-12-25")));
    std::istringstream curveText("valuation,2026-12-04\n2027-12-04,5.0\n2031-12-04,6.0\n");
    const DiscountCurve curve = loadCurve(curveText);
    CHECK(curve.discountFactor(day("2027-12-04")) < 1.0);
    std::istringstream brokenCurve("2027-12-04,5.0\n");
    CHECK_THROWS(loadCurve(brokenCurve));
}

int main() {
    testDates();
    testDayCounts();
    testSchedule();
    testPricingKnownValues();
    testPricingInvariants();
    testEdgeCasesAndRejections();
    testCurve();
    testElasticity();
    testBatch();
    std::printf("\n%d checks, %d failures\n", g_checkCount, g_failureCount);
    return g_failureCount == 0 ? 0 : 1;
}
