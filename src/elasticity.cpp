#include "elasticity.hpp"

#include <cmath>
#include <stdexcept>

namespace ypx {

ElasticityFit fitConstantElasticityDemand(const std::vector<DemandObservation>& observations) {
    if (observations.size() < 3) throw std::invalid_argument("need at least 3 observations");
    const double count = static_cast<double>(observations.size());
    double sumLogPrice = 0.0, sumLogQuantity = 0.0;
    for (const DemandObservation& observation : observations) {
        if (!(observation.price > 0.0) || !(observation.quantity > 0.0) ||
            !std::isfinite(observation.price) || !std::isfinite(observation.quantity))
            throw std::invalid_argument("price and quantity must be positive and finite");
        sumLogPrice += std::log(observation.price);
        sumLogQuantity += std::log(observation.quantity);
    }
    const double meanLogPrice = sumLogPrice / count;
    const double meanLogQuantity = sumLogQuantity / count;

    double priceVariationSum = 0.0, crossVariationSum = 0.0, quantityVariationSum = 0.0;
    for (const DemandObservation& observation : observations) {
        const double priceDeviation = std::log(observation.price) - meanLogPrice;
        const double quantityDeviation = std::log(observation.quantity) - meanLogQuantity;
        priceVariationSum += priceDeviation * priceDeviation;
        crossVariationSum += priceDeviation * quantityDeviation;
        quantityVariationSum += quantityDeviation * quantityDeviation;
    }
    if (!(priceVariationSum > 1e-18)) throw std::invalid_argument("prices have no variation");

    ElasticityFit fit;
    fit.observationCount = observations.size();
    fit.elasticity = crossVariationSum / priceVariationSum;
    fit.intercept = meanLogQuantity - fit.elasticity * meanLogPrice;
    const double residualSum = std::fmax(0.0, quantityVariationSum - fit.elasticity * crossVariationSum);
    fit.rSquared = quantityVariationSum > 0.0 ? 1.0 - residualSum / quantityVariationSum : 1.0;
    fit.slopeStandardError = std::sqrt(residualSum / (count - 2.0) / priceVariationSum);
    return fit;
}

double profitMaximisingPrice(double unitCost, double elasticity) {
    if (!(unitCost > 0.0)) throw std::invalid_argument("unit cost must be positive");
    if (!(elasticity < -1.0)) throw std::invalid_argument("profit-maximising price exists only for elasticity < -1");
    return unitCost * elasticity / (1.0 + elasticity);
}

}  // namespace ypx
