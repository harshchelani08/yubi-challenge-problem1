#include "batch.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <thread>

namespace ypx {

namespace {

std::vector<std::string> splitCsvLine(const std::string& line) {
    std::vector<std::string> fields;
    std::string current;
    for (char character : line) {
        if (character == ',') { fields.push_back(current); current.clear(); }
        else if (character != '\r') current.push_back(character);
    }
    fields.push_back(current);
    for (std::string& field : fields) {
        const size_t first = field.find_first_not_of(" \t");
        const size_t last = field.find_last_not_of(" \t");
        field = (first == std::string::npos) ? "" : field.substr(first, last - first + 1);
    }
    return fields;
}

double parseFiniteNumber(const std::string& text, const char* fieldName) {
    if (text.empty()) throw std::invalid_argument(std::string("missing ") + fieldName);
    char* end = nullptr;
    const double value = std::strtod(text.c_str(), &end);
    if (end == text.c_str() || *end != '\0' || !std::isfinite(value))
        throw std::invalid_argument(std::string("invalid number in ") + fieldName + ": '" + text + "'");
    return value;
}

std::string sanitise(std::string message) {
    for (char& character : message) if (character == ',' || character == '\n') character = ';';
    return message;
}

std::string formatNumber(double value) {
    if (value == 0.0) value = 0.0;  // normalise -0.0
    char buffer[64];
    std::snprintf(buffer, sizeof buffer, "%.8f", value);
    return buffer;
}

}  // namespace

std::vector<ParsedRow> parseRequests(std::istream& input) {
    std::vector<ParsedRow> rows;
    std::string line;
    while (std::getline(input, line)) {
        if (line.empty() || line[0] == '#' || line == "\r" || line.rfind("id,", 0) == 0) continue;
        ParsedRow row;
        const std::vector<std::string> fields = splitCsvLine(line);
        row.id = fields.empty() ? "" : fields[0];
        try {
            if (fields.size() != 10) throw std::invalid_argument("expected 10 fields, got " + std::to_string(fields.size()));
            if (row.id.empty()) throw std::invalid_argument("missing id");
            BondTerms& terms = row.request.terms;
            terms.id = row.id;
            terms.issue = Date::parseIso(fields[1]);
            terms.maturity = Date::parseIso(fields[2]);
            terms.couponRate = parseFiniteNumber(fields[3], "coupon_pct") / 100.0;
            const double frequencyValue = parseFiniteNumber(fields[4], "frequency");
            if (frequencyValue != std::floor(frequencyValue) || frequencyValue < 0 || frequencyValue > 12)
                throw std::invalid_argument("frequency must be an integer");
            terms.frequency = static_cast<int>(frequencyValue);
            terms.dayCount = parseDayCount(fields[5]);
            terms.businessDayConvention = parseBusinessDayConvention(fields[6]);
            row.request.settlement = Date::parseIso(fields[7]);
            if (fields[8] != "Y" && fields[8] != "P") throw std::invalid_argument("mode must be Y or P");
            row.request.mode = fields[8][0];
            const double rawValue = parseFiniteNumber(fields[9], "value");
            row.request.value = (row.request.mode == 'Y') ? rawValue / 100.0 : rawValue;
            row.valid = true;
        } catch (const std::exception& problem) {
            row.valid = false;
            row.error = sanitise(problem.what());
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

void loadHolidays(std::istream& input, Calendar& calendar) {
    std::string line;
    while (std::getline(input, line)) {
        if (line.empty() || line[0] == '#') continue;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        calendar.addHoliday(Date::parseIso(line));
    }
}

DiscountCurve loadCurve(std::istream& input) {
    std::string line;
    bool haveValuation = false;
    Date valuation;
    std::vector<CurveNode> nodes;
    while (std::getline(input, line)) {
        if (line.empty() || line[0] == '#') continue;
        const std::vector<std::string> fields = splitCsvLine(line);
        if (fields.size() != 2) throw std::invalid_argument("curve rows need 2 fields");
        if (!haveValuation) {
            if (fields[0] != "valuation") throw std::invalid_argument("curve file must start with 'valuation,<date>'");
            valuation = Date::parseIso(fields[1]);
            haveValuation = true;
        } else {
            nodes.push_back({Date::parseIso(fields[0]), parseFiniteNumber(fields[1], "zero_pct") / 100.0});
        }
    }
    if (!haveValuation) throw std::invalid_argument("empty curve file");
    return DiscountCurve(valuation, nodes);
}

PricingRow priceOne(const ParsedRow& row, const Calendar& calendar, const DiscountCurve* curve) {
    PricingRow output;
    output.id = row.id;
    if (!row.valid) { output.error = row.error; return output; }
    try {
        const PricingRequest& request = row.request;
        const Bond bond(request.terms, calendar);
        output.result = (request.mode == 'Y') ? bond.priceFromYield(request.settlement, request.value)
                                              : bond.priceFromCleanPrice(request.settlement, request.value);
        if (curve != nullptr) {
            output.hasCurve = true;
            output.curveCleanPrice = bond.cleanPriceFromCurve(request.settlement, *curve, 0.0);
            output.zSpreadBasisPoints =
                1e4 * bond.zSpreadFromCleanPrice(request.settlement, *curve, output.result.cleanPrice);
        }
        output.ok = true;
    } catch (const std::exception& problem) {
        output.ok = false;
        output.error = sanitise(problem.what());
    }
    return output;
}

std::vector<PricingRow> priceAll(const std::vector<ParsedRow>& rows, const Calendar& calendar,
                                 const DiscountCurve* curve, unsigned threadCount) {
    std::vector<PricingRow> results(rows.size());
    if (threadCount < 1) threadCount = 1;
    const size_t chunk = (rows.size() + threadCount - 1) / threadCount;
    auto work = [&](size_t begin, size_t end) {
        for (size_t index = begin; index < end; ++index) results[index] = priceOne(rows[index], calendar, curve);
    };
    if (threadCount == 1 || rows.size() < 2) { work(0, rows.size()); return results; }
    std::vector<std::thread> workers;
    for (unsigned worker = 0; worker < threadCount; ++worker) {
        const size_t begin = std::min(rows.size(), worker * chunk);
        const size_t end = std::min(rows.size(), begin + chunk);
        if (begin < end) workers.emplace_back(work, begin, end);
    }
    for (std::thread& worker : workers) worker.join();
    return results;
}

std::string formatHeader(bool withCurve) {
    std::string header = "id,status,clean_price,dirty_price,accrued,yield_pct,macaulay_duration,"
                         "modified_duration,convexity,dv01,price_yield_elasticity";
    if (withCurve) header += ",curve_clean_price,z_spread_bps";
    return header;
}

std::string formatRow(const PricingRow& row, bool withCurve) {
    if (!row.ok) {
        std::string line = row.id + ",ERROR:" + row.error;
        const int emptyColumns = withCurve ? 11 : 9;
        for (int i = 0; i < emptyColumns; ++i) line += ",";
        return line;
    }
    const PricingResult& result = row.result;
    std::string line = row.id + ",OK," + formatNumber(result.cleanPrice) + "," + formatNumber(result.dirtyPrice) + "," +
                       formatNumber(result.accruedInterest) + "," + formatNumber(result.yield * 100.0) + "," +
                       formatNumber(result.macaulayDuration) + "," + formatNumber(result.modifiedDuration) + "," +
                       formatNumber(result.convexity) + "," + formatNumber(result.dv01) + "," +
                       formatNumber(result.priceYieldElasticity);
    if (withCurve) line += "," + formatNumber(row.curveCleanPrice) + "," + formatNumber(row.zSpreadBasisPoints);
    return line;
}

}  // namespace ypx
