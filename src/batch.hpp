#pragma once
#include <istream>
#include <string>
#include <vector>

#include "bond.hpp"

namespace ypx {

// mode 'Y': value is a yield in percent -> engine returns price.
// mode 'P': value is a clean price per 100 -> engine solves the yield.
struct PricingRequest {
    BondTerms terms;
    Date settlement;
    char mode = 'Y';
    double value = 0.0;
};

struct ParsedRow {
    bool valid = false;
    std::string id;
    std::string error;
    PricingRequest request;
};

struct PricingRow {
    std::string id;
    bool ok = false;
    std::string error;
    PricingResult result;
    bool hasCurve = false;
    double curveCleanPrice = 0.0;
    double zSpreadBasisPoints = 0.0;
};

// CSV: id,issue,maturity,coupon_pct,frequency,day_count,bdc,settlement,mode,value
// Malformed rows never abort the batch: they come back as invalid rows with an error message.
std::vector<ParsedRow> parseRequests(std::istream& input);
void loadHolidays(std::istream& input, Calendar& calendar);
// Format: first line "valuation,YYYY-MM-DD"; then "YYYY-MM-DD,zero_rate_pct" per node.
DiscountCurve loadCurve(std::istream& input);

PricingRow priceOne(const ParsedRow& row, const Calendar& calendar, const DiscountCurve* curve);

// Deterministic: contiguous static partition, each result written to its own slot, so the
// output is independent of thread count and scheduling.
std::vector<PricingRow> priceAll(const std::vector<ParsedRow>& rows, const Calendar& calendar,
                                 const DiscountCurve* curve, unsigned threadCount);

std::string formatHeader(bool withCurve);
std::string formatRow(const PricingRow& row, bool withCurve);

}  // namespace ypx
