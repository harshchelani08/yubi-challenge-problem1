#include "curve.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ypx {

DiscountCurve::DiscountCurve(Date valuationDate, const std::vector<CurveNode>& nodes)
    : valuationDate_(valuationDate) {
    if (nodes.empty()) throw std::invalid_argument("curve needs at least one node");
    nodeYears_.push_back(0.0);
    nodeLogDiscount_.push_back(0.0);
    for (const CurveNode& node : nodes) {
        const double years = node.date.daysSince(valuationDate) / 365.0;
        if (!(years > nodeYears_.back())) throw std::invalid_argument("curve nodes must be strictly increasing and after valuation");
        if (!(node.continuousZeroRate > -0.5 && node.continuousZeroRate < 1.0))
            throw std::invalid_argument("zero rate out of sane range");
        nodeYears_.push_back(years);
        nodeLogDiscount_.push_back(-node.continuousZeroRate * years);
    }
}

double DiscountCurve::discountFactor(Date date) const {
    const double years = date.daysSince(valuationDate_) / 365.0;
    if (years <= 0.0) return 1.0;
    const size_t nodeCount = nodeYears_.size();
    size_t upper = static_cast<size_t>(std::upper_bound(nodeYears_.begin(), nodeYears_.end(), years) - nodeYears_.begin());
    if (upper >= nodeCount) upper = nodeCount - 1;  // extrapolate along the last segment's forward
    const size_t lower = upper - 1;
    const double slope = (nodeLogDiscount_[upper] - nodeLogDiscount_[lower]) /
                         (nodeYears_[upper] - nodeYears_[lower]);
    return std::exp(nodeLogDiscount_[lower] + slope * (years - nodeYears_[lower]));
}

}  // namespace ypx
