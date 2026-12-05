#pragma once
#include <utility>
#include <vector>

#include "date.hpp"

namespace ypx {

struct CurveNode {
    Date date;
    double continuousZeroRate;  // decimal, continuously compounded, ACT/365F from valuation
};

// Discount curve with log-linear interpolation of discount factors (piecewise-constant
// forwards) and flat-forward extrapolation. Guarantees positive discount factors.
class DiscountCurve {
public:
    DiscountCurve(Date valuationDate, const std::vector<CurveNode>& nodes);
    double discountFactor(Date date) const;
    Date valuationDate() const { return valuationDate_; }

private:
    Date valuationDate_;
    std::vector<double> nodeYears_;
    std::vector<double> nodeLogDiscount_;
};

}  // namespace ypx
