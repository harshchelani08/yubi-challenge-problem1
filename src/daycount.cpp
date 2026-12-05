#include "daycount.hpp"

#include <algorithm>

namespace ypx {

DayCount parseDayCount(const std::string& name) {
    if (name == "30/360") return DayCount::Thirty360;        // US bond basis
    if (name == "30E/360") return DayCount::ThirtyE360;      // Eurobond basis
    if (name == "ACT/360") return DayCount::Act360;
    if (name == "ACT/365F") return DayCount::Act365Fixed;
    if (name == "ACT/ACT") return DayCount::ActActIsda;
    if (name == "ACT/ACT-ICMA") return DayCount::ActActIcma;
    throw std::invalid_argument("unknown day count: " + name);
}

static int thirtyDayMonthCount(Date start, Date end, bool european) {
    const CivilDate from = start.civil();
    const CivilDate to = end.civil();
    int fromDay = std::min(from.day, 30);
    int toDay = to.day;
    if (european) {
        toDay = std::min(toDay, 30);
    } else if (fromDay == 30) {
        toDay = std::min(toDay, 30);
    }
    return 360 * (to.year - from.year) + 30 * (to.month - from.month) + (toDay - fromDay);
}

static double actActIsda(Date start, Date end) {
    const int startYear = start.civil().year;
    const int endYear = end.civil().year;
    double fraction = 0.0;
    for (int year = startYear; year <= endYear; ++year) {
        const Date yearOpen = Date::fromCivil(year, 1, 1);
        const Date yearClose = Date::fromCivil(year + 1, 1, 1);
        const Date segmentStart = start > yearOpen ? start : yearOpen;
        const Date segmentEnd = end < yearClose ? end : yearClose;
        if (segmentEnd <= segmentStart) continue;
        const double daysInYear = isLeapYear(year) ? 366.0 : 365.0;
        fraction += segmentEnd.daysSince(segmentStart) / daysInYear;
    }
    return fraction;
}

double yearFraction(DayCount convention, Date start, Date end, Date refStart, Date refEnd,
                    int frequency) {
    if (end < start) return -yearFraction(convention, end, start, refStart, refEnd, frequency);
    if (end == start) return 0.0;
    switch (convention) {
        case DayCount::Thirty360: return thirtyDayMonthCount(start, end, false) / 360.0;
        case DayCount::ThirtyE360: return thirtyDayMonthCount(start, end, true) / 360.0;
        case DayCount::Act360: return end.daysSince(start) / 360.0;
        case DayCount::Act365Fixed: return end.daysSince(start) / 365.0;
        case DayCount::ActActIsda: return actActIsda(start, end);
        case DayCount::ActActIcma: {
            if (frequency <= 0) return actActIsda(start, end);  // no coupon period to reference
            const int referenceDays = refEnd.daysSince(refStart);
            if (referenceDays <= 0) throw std::invalid_argument("invalid ICMA reference period");
            return end.daysSince(start) / (static_cast<double>(frequency) * referenceDays);
        }
    }
    throw std::logic_error("unreachable day count");
}

}  // namespace ypx
