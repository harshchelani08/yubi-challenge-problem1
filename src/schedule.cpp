#include "schedule.hpp"

#include <algorithm>

namespace ypx {

static void validateTerms(const BondTerms& terms) {
    const int frequency = terms.frequency;
    if (!(frequency == 0 || frequency == 1 || frequency == 2 || frequency == 4 || frequency == 12))
        throw std::invalid_argument("frequency must be one of 0,1,2,4,12");
    if (!(terms.couponRate >= 0.0 && terms.couponRate <= 1.0))
        throw std::invalid_argument("coupon rate must be within [0%, 100%]");
    if (!(terms.issue < terms.maturity))
        throw std::invalid_argument("maturity must be after issue");
    if (terms.maturity.daysSince(terms.issue) > 366 * 100)
        throw std::invalid_argument("tenor above 100 years not supported");
}

Schedule buildSchedule(const BondTerms& terms, const Calendar& calendar) {
    validateTerms(terms);
    Schedule schedule;

    if (terms.frequency == 0) {
        schedule.periods.push_back({terms.issue, terms.maturity,
                                    calendar.adjust(terms.maturity, terms.businessDayConvention),
                                    terms.issue, terms.maturity, true, 0.0});
        return schedule;
    }

    const int monthsPerPeriod = 12 / terms.frequency;
    const bool snapToEndOfMonth = terms.maturity.isEndOfMonth();

    std::vector<Date> boundaries{terms.maturity};
    bool firstPeriodIsStub = false;
    for (int stepsBack = 1;; ++stepsBack) {
        const Date candidate =
            terms.maturity.addMonths(-stepsBack * monthsPerPeriod, snapToEndOfMonth);
        if (candidate <= terms.issue) {
            firstPeriodIsStub = candidate < terms.issue;
            boundaries.push_back(terms.issue);
            break;
        }
        boundaries.push_back(candidate);
    }
    std::reverse(boundaries.begin(), boundaries.end());

    const bool actualDaysConvention = terms.dayCount == DayCount::Act360 ||
                                      terms.dayCount == DayCount::Act365Fixed ||
                                      terms.dayCount == DayCount::ActActIsda;

    for (size_t index = 0; index + 1 < boundaries.size(); ++index) {
        const Date start = boundaries[index];
        const Date end = boundaries[index + 1];
        const bool isStub = (index == 0 && firstPeriodIsStub);
        const Date referenceStart = isStub ? end.addMonths(-monthsPerPeriod, snapToEndOfMonth) : start;

        double yearsInPeriod;
        if (!isStub && !actualDaysConvention) {
            // 30/360 family and ICMA: a regular period pays exactly 1/frequency of the annual coupon.
            yearsInPeriod = 1.0 / terms.frequency;
        } else {
            yearsInPeriod = yearFraction(terms.dayCount, start, end, referenceStart, end, terms.frequency);
        }
        schedule.periods.push_back({start, end, calendar.adjust(end, terms.businessDayConvention),
                                    referenceStart, end, !isStub,
                                    100.0 * terms.couponRate * yearsInPeriod});
    }
    return schedule;
}

}  // namespace ypx
