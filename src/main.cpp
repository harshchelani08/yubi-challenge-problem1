// ypx: deterministic bond pricing engine CLI.
//   ypx price --input bonds.csv [--holidays file] [--curve file] [--threads N]
//   ypx elasticity --input observations.csv --unit-cost C
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <thread>

#include "batch.hpp"
#include "elasticity.hpp"

namespace {

const char* optionValue(int argc, char** argv, const char* name) {
    for (int i = 2; i + 1 < argc; ++i) if (std::strcmp(argv[i], name) == 0) return argv[i + 1];
    return nullptr;
}

int runPrice(int argc, char** argv) {
    const char* inputPath = optionValue(argc, argv, "--input");
    if (inputPath == nullptr) { std::fprintf(stderr, "missing --input\n"); return 2; }
    std::ifstream inputFile(inputPath);
    if (!inputFile) { std::fprintf(stderr, "cannot open %s\n", inputPath); return 2; }

    ypx::Calendar calendar;
    if (const char* holidayPath = optionValue(argc, argv, "--holidays")) {
        std::ifstream holidayFile(holidayPath);
        if (!holidayFile) { std::fprintf(stderr, "cannot open %s\n", holidayPath); return 2; }
        ypx::loadHolidays(holidayFile, calendar);
    }
    std::unique_ptr<ypx::DiscountCurve> curve;
    if (const char* curvePath = optionValue(argc, argv, "--curve")) {
        std::ifstream curveFile(curvePath);
        if (!curveFile) { std::fprintf(stderr, "cannot open %s\n", curvePath); return 2; }
        curve.reset(new ypx::DiscountCurve(ypx::loadCurve(curveFile)));
    }
    unsigned threadCount = std::max(1u, std::thread::hardware_concurrency());
    if (const char* threadText = optionValue(argc, argv, "--threads")) threadCount = static_cast<unsigned>(std::atoi(threadText));

    const std::vector<ypx::ParsedRow> rows = ypx::parseRequests(inputFile);
    const std::vector<ypx::PricingRow> results = ypx::priceAll(rows, calendar, curve.get(), threadCount);
    std::printf("%s\n", ypx::formatHeader(curve != nullptr).c_str());
    for (const ypx::PricingRow& row : results) std::printf("%s\n", ypx::formatRow(row, curve != nullptr).c_str());
    return 0;
}

int runElasticity(int argc, char** argv) {
    const char* inputPath = optionValue(argc, argv, "--input");
    const char* costText = optionValue(argc, argv, "--unit-cost");
    if (inputPath == nullptr) { std::fprintf(stderr, "missing --input\n"); return 2; }
    std::ifstream inputFile(inputPath);
    if (!inputFile) { std::fprintf(stderr, "cannot open %s\n", inputPath); return 2; }
    std::vector<ypx::DemandObservation> observations;
    std::string line;
    while (std::getline(inputFile, line)) {
        double price, quantity;
        if (std::sscanf(line.c_str(), "%lf,%lf", &price, &quantity) == 2) observations.push_back({price, quantity});
    }
    try {
        const ypx::ElasticityFit fit = ypx::fitConstantElasticityDemand(observations);
        std::printf("observations=%zu elasticity=%.6f std_error=%.6f r_squared=%.6f\n", fit.observationCount,
                    fit.elasticity, fit.slopeStandardError, fit.rSquared);
        if (costText != nullptr)
            std::printf("profit_maximising_price=%.6f\n", ypx::profitMaximisingPrice(std::atof(costText), fit.elasticity));
    } catch (const std::exception& problem) {
        std::fprintf(stderr, "error: %s\n", problem.what());
        return 1;
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc >= 2 && std::strcmp(argv[1], "price") == 0) return runPrice(argc, argv);
    if (argc >= 2 && std::strcmp(argv[1], "elasticity") == 0) return runElasticity(argc, argv);
    std::fprintf(stderr, "usage: ypx price --input F [--holidays F] [--curve F] [--threads N]\n"
                         "       ypx elasticity --input F [--unit-cost C]\n");
    return 2;
}
