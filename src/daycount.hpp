#pragma once
#include <string>

#include "date.hpp"

namespace ypx {

enum class DayCount { Thirty360, ThirtyE360, Act360, Act365Fixed, ActActIsda, ActActIcma };

DayCount parseDayCount(const std::string& name);

// Year fraction of [start, end]. refStart/refEnd/frequency matter only for ACT/ACT ICMA
// (they describe the notional regular coupon period containing the interval).
double yearFraction(DayCount convention, Date start, Date end, Date refStart, Date refEnd,
                    int frequency);

}  // namespace ypx
