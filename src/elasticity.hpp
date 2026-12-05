#pragma once
#include <vector>

namespace ypx {

// Observed (price, traded quantity) pairs for one bond, e.g. from RFQ / trade history.
struct DemandObservation {
    double price;
    double quantity;
};

// Constant-elasticity demand model  Q = A * P^e  fitted by OLS in log-log space.
struct ElasticityFit {
    double elasticity;      // e (negative for normal demand)
    double intercept;       // ln A
    double rSquared;
    double slopeStandardError;
    size_t observationCount;
};

ElasticityFit fitConstantElasticityDemand(const std::vector<DemandObservation>& observations);

// Revenue-margin-maximising price for unit cost c under constant elasticity e < -1:
//   p* = c * e / (1 + e)      (Lerner / inverse-elasticity markup rule)
double profitMaximisingPrice(double unitCost, double elasticity);

}  // namespace ypx
