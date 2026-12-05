#pragma once
#include <vector>

#include "curve.hpp"
#include "schedule.hpp"

namespace ypx {

// All prices are per 100 nominal. Yields are annual nominal rates, decimal,
// compounded at the bond's coupon frequency (annually for zero-coupon bonds).
struct PricingResult {
    double cleanPrice = 0.0;
    double dirtyPrice = 0.0;
    double accruedInterest = 0.0;
    double yield = 0.0;
    double macaulayDuration = 0.0;       // years
    double modifiedDuration = 0.0;       // years
    double convexity = 0.0;              // years^2
    double dv01 = 0.0;                   // price change per +1bp, per 100 nominal
    double priceYieldElasticity = 0.0;   // (dP/P) / (dy/y) = -modifiedDuration * yield
};

class Bond {
public:
    Bond(const BondTerms& terms, const Calendar& calendar);

    const BondTerms& terms() const { return terms_; }
    const Schedule& schedule() const { return schedule_; }

    double accruedInterest(Date settlement) const;
    PricingResult priceFromYield(Date settlement, double yield) const;
    PricingResult priceFromCleanPrice(Date settlement, double cleanPrice) const;

    // Market-data pricing: PV of scheduled cash flows on a discount curve plus a parallel
    // continuously-compounded z-spread.
    double cleanPriceFromCurve(Date settlement, const DiscountCurve& curve, double zSpread) const;
    double zSpreadFromCleanPrice(Date settlement, const DiscountCurve& curve, double cleanPrice) const;

private:
    struct Flow {
        double amount;
        double periodsFromSettlement;  // in coupon periods; fractional first period
    };
    struct SettlementView {
        std::vector<Flow> flows;
        double accruedInterest;
        double compoundingFrequency;
    };

    SettlementView buildView(Date settlement) const;
    static double dirtyPriceAt(const SettlementView& view, double periodicYield);
    static double solvePeriodicYield(const SettlementView& view, double targetDirtyPrice);
    static PricingResult analyticsAt(const SettlementView& view, double periodicYield);
    double dirtyPriceFromCurve(Date settlement, const DiscountCurve& curve, double zSpread) const;
    void requireValidSettlement(Date settlement) const;

    BondTerms terms_;
    Schedule schedule_;
};

}  // namespace ypx
