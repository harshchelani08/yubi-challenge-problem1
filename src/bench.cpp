// Throughput / latency benchmark on a deterministic synthetic book of bonds.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <thread>

#include "batch.hpp"

namespace {

struct SplitMix64 {  // fixed-seed generator => identical book on every run and machine
    uint64_t state;
    uint64_t next() {
        state += 0x9E3779B97F4A7C15ULL;
        uint64_t mixed = state;
        mixed = (mixed ^ (mixed >> 30)) * 0xBF58476D1CE4E5B9ULL;
        mixed = (mixed ^ (mixed >> 27)) * 0x94D049BB133111EBULL;
        return mixed ^ (mixed >> 31);
    }
    double uniform(double low, double high) { return low + (high - low) * ((next() >> 11) * (1.0 / 9007199254740992.0)); }
    int integerBelow(int bound) { return static_cast<int>(next() % static_cast<uint64_t>(bound)); }
};

std::vector<ypx::ParsedRow> makeBook(size_t bondCount) {
    SplitMix64 random{20261204};
    static const int frequencies[] = {1, 2, 2, 2, 4, 12, 0};
    static const ypx::DayCount dayCounts[] = {ypx::DayCount::Thirty360, ypx::DayCount::ThirtyE360, ypx::DayCount::Act360,
                                              ypx::DayCount::Act365Fixed, ypx::DayCount::ActActIsda, ypx::DayCount::ActActIcma};
    const ypx::Date earliestIssue = ypx::Date::fromCivil(2012, 1, 1);
    std::vector<ypx::ParsedRow> book;
    book.reserve(bondCount);
    for (size_t index = 0; index < bondCount; ++index) {
        ypx::ParsedRow row;
        row.valid = true;
        row.id = "B" + std::to_string(index);
        ypx::PricingRequest& request = row.request;
        request.terms.id = row.id;
        request.terms.issue = earliestIssue.addDays(random.integerBelow(365 * 14));
        const int tenorDays = 365 * (1 + random.integerBelow(29)) + random.integerBelow(365);
        request.terms.maturity = request.terms.issue.addDays(tenorDays);
        request.terms.couponRate = random.uniform(0.0, 0.10);
        request.terms.frequency = frequencies[random.integerBelow(7)];
        request.terms.dayCount = dayCounts[random.integerBelow(6)];
        request.terms.businessDayConvention = ypx::BusinessDayConvention::ModifiedFollowing;
        request.settlement = request.terms.issue.addDays(1 + random.integerBelow(tenorDays - 1));
        request.mode = 'Y';
        request.value = random.uniform(0.005, 0.15);
        book.push_back(std::move(row));
    }
    return book;
}

double secondsSince(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

double percentile(std::vector<double>& sortedValues, double fraction) {
    return sortedValues[static_cast<size_t>(fraction * (sortedValues.size() - 1))];
}

}  // namespace

int main(int argc, char** argv) {
    const size_t bondCount = (argc > 1) ? static_cast<size_t>(std::atol(argv[1])) : 200000;
    const unsigned hardwareThreads = std::max(1u, std::thread::hardware_concurrency());
    ypx::Calendar calendar;
    std::vector<ypx::ParsedRow> yieldBook = makeBook(bondCount);

    std::printf("environment: hardware_threads=%u bonds=%zu seed=20261204 (compile: -O2 -ffp-contract=off)\n", hardwareThreads, bondCount);

    // 1) price-from-yield throughput, 1 thread and all threads
    for (unsigned threads : {1u, hardwareThreads}) {
        const auto start = std::chrono::steady_clock::now();
        const std::vector<ypx::PricingRow> results = ypx::priceAll(yieldBook, calendar, nullptr, threads);
        const double elapsed = secondsSince(start);
        size_t okCount = 0;
        for (const ypx::PricingRow& row : results) okCount += row.ok ? 1 : 0;
        std::printf("price_from_yield threads=%u ok=%zu/%zu elapsed=%.3fs throughput=%.0f bonds/s\n", threads, okCount,
                    results.size(), elapsed, results.size() / elapsed);
        if (threads == hardwareThreads) break;
    }

    // 2) yield-from-price (root solve): feed back the prices, verify round-trip accuracy
    const std::vector<ypx::PricingRow> priced = ypx::priceAll(yieldBook, calendar, nullptr, hardwareThreads);
    std::vector<ypx::ParsedRow> priceBook;
    std::vector<double> originalYields;
    for (size_t index = 0; index < yieldBook.size(); ++index) {
        if (!priced[index].ok) continue;
        ypx::ParsedRow row = yieldBook[index];
        row.request.mode = 'P';
        row.request.value = priced[index].result.cleanPrice;
        originalYields.push_back(yieldBook[index].request.value);
        priceBook.push_back(std::move(row));
    }
    {
        const auto start = std::chrono::steady_clock::now();
        const std::vector<ypx::PricingRow> solved = ypx::priceAll(priceBook, calendar, nullptr, 1);
        const double elapsed = secondsSince(start);
        double worstYieldErrorBasisPoints = 0.0;
        size_t failures = 0;
        for (size_t index = 0; index < solved.size(); ++index) {
            if (!solved[index].ok) { ++failures; continue; }
            worstYieldErrorBasisPoints = std::max(worstYieldErrorBasisPoints, 1e4 * std::fabs(solved[index].result.yield - originalYields[index]));
        }
        std::printf("yield_from_price threads=1 solved=%zu failures=%zu elapsed=%.3fs throughput=%.0f bonds/s worst_roundtrip_yield_error=%.3e bp\n",
                    solved.size() - failures, failures, elapsed, solved.size() / elapsed, worstYieldErrorBasisPoints);
    }

    // 3) per-bond latency distribution (single thread, includes schedule construction)
    const size_t sampleCount = std::min<size_t>(yieldBook.size(), 100000);
    std::vector<double> latenciesMicroseconds;
    latenciesMicroseconds.reserve(sampleCount);
    for (size_t index = 0; index < sampleCount; ++index) {
        const auto start = std::chrono::steady_clock::now();
        const ypx::PricingRow row = ypx::priceOne(yieldBook[index], calendar, nullptr);
        latenciesMicroseconds.push_back(secondsSince(start) * 1e6);
        if (!row.ok && row.error.empty()) return 1;
    }
    std::sort(latenciesMicroseconds.begin(), latenciesMicroseconds.end());
    std::printf("latency_us (price_from_yield, n=%zu): p50=%.2f p90=%.2f p99=%.2f p99.9=%.2f max=%.2f\n", sampleCount,
                percentile(latenciesMicroseconds, 0.50), percentile(latenciesMicroseconds, 0.90),
                percentile(latenciesMicroseconds, 0.99), percentile(latenciesMicroseconds, 0.999), latenciesMicroseconds.back());
    return 0;
}
