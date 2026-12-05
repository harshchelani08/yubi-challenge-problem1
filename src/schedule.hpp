#pragma once
#include <string>
#include <vector>

#include "calendar.hpp"
#include "daycount.hpp"

namespace ypx {

// Term sheet of a fixed-rate bullet bond (or zero-coupon when frequency == 0).
// All prices and cash flows are quoted per 100 of nominal.
struct BondTerms {
    std::string id;
    Date issue;
    Date maturity;
    double couponRate = 0.0;  // annual, decimal (0.065 == 6.5%)
    int frequency = 2;        // coupons per year: 0 (zero), 1, 2, 4, 12
    DayCount dayCount = DayCount::Thirty360;
    BusinessDayConvention businessDayConvention = BusinessDayConvention::ModifiedFollowing;
};

struct CouponPeriod {
    Date accrualStart;   // unadjusted
    Date accrualEnd;     // unadjusted
    Date paymentDate;    // business-day adjusted accrualEnd
    Date referenceStart; // notional regular period (ACT/ACT ICMA)
    Date referenceEnd;
    bool isRegular;
    double couponAmount; // per 100 nominal
};

struct Schedule {
    std::vector<CouponPeriod> periods;
};

// Builds the schedule backward from maturity (so odd-length stubs fall at the front),
// anchoring every date to maturity to avoid month-end drift.
Schedule buildSchedule(const BondTerms& terms, const Calendar& calendar);

}  // namespace ypx
