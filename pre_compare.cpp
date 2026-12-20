#include "Algorithm.h"
#include "PreStarBDD.h"
#include "PreStarComparison.h"
#include "PreStarOutput.h"
#include "parser.h"
#include "experiments/Diagnostics.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

template<class F>
double timeCall(RA& result, F run) {
    const auto begin = Clock::now();
    RA returned = run();
    const auto end = Clock::now();
    result = std::move(returned);
    return std::chrono::duration<double, std::milli>(end - begin).count();
}

struct Sample {
    double explicitTotalMs = 0;
    ExplicitMetrics explicitPhases;
    double bddTotalMs = 0;
    BDDMetrics bddPhases;

    double explicitOutsideMs() const {
        return explicitTotalMs - explicitPhases.initializationMs - explicitPhases.saturationMs;
    }

    double bddOutsideMs() const {
        // push is already included in saturation.
        return bddTotalMs - bddPhases.initializationMs - bddPhases.saturationMs - bddPhases.restorationMs;
    }
};

// Use the same column definitions for individual samples and statistics.
struct Metric {
    const char* name;
    double (*value)(const Sample&);
};

constexpr Metric metrics[] = {
    {"explicit_total_ms", [](const Sample& s) { return s.explicitTotalMs; }},
    {"explicit_init_ms", [](const Sample& s) { return s.explicitPhases.initializationMs; }},
    {"explicit_saturation_ms", [](const Sample& s) { return s.explicitPhases.saturationMs; }},
    {"explicit_outside_phases_ms", [](const Sample& s) { return s.explicitOutsideMs(); }},
    {"bdd_total_ms", [](const Sample& s) { return s.bddTotalMs; }},
    {"bdd_init_ms", [](const Sample& s) { return s.bddPhases.initializationMs; }},
    {"bdd_saturation_ms", [](const Sample& s) { return s.bddPhases.saturationMs; }},
    {"bdd_restoration_ms", [](const Sample& s) { return s.bddPhases.restorationMs; }},
    {"bdd_push_ms", [](const Sample& s) { return s.bddPhases.pushMs; }},
    {"bdd_outside_phases_ms", [](const Sample& s) { return s.bddOutsideMs(); }},
};

Sample runPair(
    const RPDS& rpds, const RA& input, bool strict, bool bddFirst,
    std::size_t& size, RA* savedExplicit = nullptr, RA* savedBDD = nullptr) {
    RA explicitRA, bddRA;
    Sample sample;
    auto runExplicit = [&] {
        sample.explicitTotalMs = timeCall(explicitRA, [&] {
            return Algorithm{}.preStar(rpds, input, strict, nullptr, &sample.explicitPhases);
        });
    };
    auto runBDD = [&] {
        sample.bddTotalMs = timeCall(bddRA, [&] {
            return preStarBDD(rpds, input, strict, &sample.bddPhases);
        });
    };
    if (bddFirst) {
        runBDD();
        runExplicit();
    } else {
        runExplicit();
        runBDD();
    }
    pre_comparison::requireSameResult(explicitRA, bddRA);
    size = explicitRA.delta.size();
    // Retain only the final run, after both timers have stopped.
    if (savedExplicit) *savedExplicit = std::move(explicitRA);
    if (savedBDD) *savedBDD = std::move(bddRA);
    return sample;
}

double printSummary(std::ostream& output, const Metric& metric, const std::vector<Sample>& samples) {
    std::vector<double> values;
    for (const Sample& sample : samples) {
        values.push_back(metric.value(sample));
    }
    std::sort(values.begin(), values.end());
    const auto n = values.size();
    const double median = (values[(n - 1) / 2] + values[n / 2]) / 2;
    output << metric.name << ',' << median << ',' << values.front() << ',' << values.back() << '\n';
    return median;
}

void printComparison(std::ostream& output, const std::string& phase,
                     const std::map<std::string, double>& medians) {
    const double explicitMedian = medians.at("explicit_" + phase + "_ms");
    const double bddMedian = medians.at("bdd_" + phase + "_ms");
    output << "explicit_" << phase << "_median_ms=" << explicitMedian << '\n'
           << "bdd_" << phase << "_median_ms=" << bddMedian << '\n'
           << phase << "_speedup=";
    if (bddMedian == 0) {
        output << "N/A\n";
    } else {
        output << explicitMedian / bddMedian << '\n';
    }
}

std::string timingReport(
    const std::vector<Sample>& samples, const std::vector<std::string>& arguments,
    bool relaxed, const RA& input, std::size_t finalSize) {

    std::ostringstream output;
    output << "[Experiment Information]\n"
           << "RPDS: " << std::filesystem::absolute(arguments[0]).lexically_normal().string() << '\n'
           << "Input RA: " << std::filesystem::absolute(arguments[1]).lexically_normal().string() << '\n'
           << "Registers: " << input.k << '\n'
           << "Validation: " << (relaxed ? "allow incoming initial transitions" : "strict") << '\n'
           << "Measured repetitions: " << samples.size() << '\n'
           << "Warm-up: 1 run per implementation (excluded)\n"
           << "Order: explicit first on odd runs, BDD first on even runs\n"
           << "Unit: milliseconds, elapsed time measured with steady_clock\n"
           << "Timed: algorithm call through return of the explicit result RA\n"
           << "Excluded: file I/O, result comparison, duplicate-candidate reconstruction\n"
           << "Explicit saturation: initial transition scheduling through worklist exhaustion, including RA insertion\n"
           << "BDD saturation: pop union through fixed point, including bdd_push_ms\n"
           << "Outside phases: total minus initialization, saturation and any restoration, including cleanup\n"
           << "Speedup: explicit median / BDD median (>1 favors BDD, <1 favors explicit, N/A for zero denominator)\n"
           << "MATCH (from, Phi::key(), to), state sets and acceptance; "
           << "input=" << input.delta.size() << ", final=" << finalSize
           << ", rounds=" << samples.back().bddPhases.rounds
           << ", peak_nodes=" << samples.back().bddPhases.peakNodes << "\n\n"
           << "[Individual Measurements]\nrun";
    for (const Metric& metric : metrics) {
        output << ',' << metric.name;
    }
    output << '\n' << std::fixed << std::setprecision(9);
    for (std::size_t i = 0; i < samples.size(); ++i) {
        output << i + 1;
        for (const Metric& metric : metrics) {
            output << ',' << metric.value(samples[i]);
        }
        output << '\n';
    }
    output << "\n[Statistical Summary]\nmetric,median_ms,min_ms,max_ms\n";
    std::map<std::string, double> medians;
    for (const Metric& metric : metrics) {
        medians.emplace(metric.name, printSummary(output, metric, samples));
    }
    output << "\n[Performance Comparison]\n";
    printComparison(output, "saturation", medians);
    printComparison(output, "total", medians);
    return output.str();
}

void saveTimingReport(const std::string& report, const std::filesystem::path& directory) {
    std::filesystem::create_directories(directory);
    const auto path = directory / "timing.txt";
    std::ofstream output(path);
    if (!output) {
        throw std::runtime_error("cannot open timing output file: " + path.string());
    }
    output << report;
    output.close();
    if (!output) {
        throw std::runtime_error("failed to write timing output file: " + path.string());
    }
}

} // namespace

int main(int argc, char* argv[]) {
    try {
        bool relaxed = false;
        bool thesisCandidates = false;
        bool diagnostics = false;
        std::filesystem::path outputDirectory;
        std::vector<std::string> arguments;
        for (int i = 1; i < argc; ++i) {
            const std::string argument = argv[i];
            if (argument == "--allow-incoming-initial") {
                relaxed = true;
            } else if (argument == "--diagnostics") {
                diagnostics = true;
            } else if (argument == "--thesis-candidates") {
                thesisCandidates = true;
            } else if (argument == "--output-dir") {
                if (++i == argc || std::string_view(argv[i]).empty()) {
                    throw std::invalid_argument("--output-dir requires a directory");
                }
                outputDirectory = argv[i];
            } else if (argument.rfind("--", 0) == 0) {
                throw std::invalid_argument("unknown option: " + argument);
            } else {
                arguments.push_back(argument);
            }
        }
        if (arguments.size() < 2 || arguments.size() > 3) {
            std::cerr << "Usage: rpds_pre_compare [--allow-incoming-initial] RPDS RA [repetitions]"
                         " [--output-dir DIRECTORY] [--thesis-candidates] [--diagnostics]\n";
            return 2;
        }
        int repetitions = 9;
        if (arguments.size() == 3) {
            const std::string_view count(arguments[2]);
            const auto end = count.data() + count.size();
            const auto parsed = std::from_chars(count.data(), end, repetitions);
            if (parsed.ec != std::errc{} || parsed.ptr != end || repetitions <= 0) {
                throw std::invalid_argument("repetitions must be a positive integer");
            }
        }

        const Parser parser;
        const RPDS rpds = parser.loadRPDS(arguments[0]);
        const RA input = parser.loadRA(arguments[1]);
        if (outputDirectory.empty()) {
            const auto raPath = std::filesystem::absolute(arguments[1]).lexically_normal();
            outputDirectory = std::filesystem::path("test-output") / "pre_compare"
                / raPath.parent_path().filename() / raPath.stem();
        }
        std::size_t finalSize = 0;
        runPair(rpds, input, !relaxed, true, finalSize); // Warm up both implementations.
        std::vector<Sample> samples;
        RA finalExplicit, finalBDD;
        for (int i = 0; i < repetitions; ++i) {
            const bool lastRun = i == repetitions - 1;
            samples.push_back(runPair(rpds, input, !relaxed, i % 2 != 0, finalSize,
                lastRun ? &finalExplicit : nullptr, lastRun ? &finalBDD : nullptr));
        }
        const std::string report = timingReport(samples, arguments, relaxed, input, finalSize);
        std::cout << report;
        // All repetitions are complete. Reconstructing candidates, serialization,
        // and disk writes are outside every benchmark interval.
        saveTimingReport(report, outputDirectory);
        if (diagnostics) {
            const bool shortPhase = std::any_of(samples.begin(), samples.end(), [](const Sample& s) {
                return std::min(s.explicitPhases.saturationMs, s.bddPhases.saturationMs) < 0.002;
            });
            experiments::saveDiagnostics(outputDirectory, rpds, input, !relaxed,
                finalExplicit, samples.back().bddPhases, shortPhase);
        }
        std::cout << "Wrote " << (outputDirectory / "timing.txt").string() << '\n';
        const auto occurrences = savePreStarResults(
            rpds, input, finalExplicit, finalBDD, !relaxed, outputDirectory, thesisCandidates);
        std::cout << "Wrote " << (outputDirectory / "explicit.ra.txt").string() << '\n'
                  << "Wrote " << (outputDirectory / "bdd.ra.txt").string() << '\n'
                  << "Wrote " << (outputDirectory / "explicit-with-duplicates.ra.txt").string() << '\n';
        if (thesisCandidates) {
            std::cout << "Wrote " << (outputDirectory / "explicit-thesis-candidates.ra.txt").string()
                      << " (" << occurrences << " transition occurrences, including input)\n";
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << '\n';
        return 1;
    }
}
