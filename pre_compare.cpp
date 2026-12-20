#include "Algorithm.h"
#include "PreStarBDD.h"
#include "PreStarComparison.h"
#include "PreStarOutput.h"
#include "parser.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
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
    result = run();
    return std::chrono::duration<double, std::milli>(Clock::now() - begin).count();
}

struct Sample {
    double explicitMs = 0;
    double bddMs = 0;
    BDDMetrics phases{};

    double outsidePhasesMs() const {
        return bddMs - phases.initializationMs - phases.saturationMs - phases.restorationMs;
    }
};

Sample runPair(
    const RPDS& rpds, const RA& input, bool strict, bool bddFirst,
    std::size_t& size, RA* savedExplicit = nullptr, RA* savedBDD = nullptr) {
    RA explicitRA, bddRA;
    Sample sample;
    auto runExplicit = [&] {
        sample.explicitMs = timeCall(explicitRA, [&] { return Algorithm{}.preStar(rpds, input, strict); });
    };
    auto runBDD = [&] {
        sample.bddMs = timeCall(bddRA, [&] { return preStarBDD(rpds, input, strict, &sample.phases); });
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

template<class F>
void printSummary(std::ostream& output, const char* label, const std::vector<Sample>& samples, F extract) {
    std::vector<double> values;
    for (const Sample& sample : samples) {
        values.push_back(extract(sample));
    }
    std::sort(values.begin(), values.end());
    const auto n = values.size();
    const double median = (values[(n - 1) / 2] + values[n / 2]) / 2;
    output << label << ',' << median << ',' << values.front() << ',' << values.back() << '\n';
}

std::string timingReport(
    const std::vector<Sample>& samples, const std::vector<std::string>& arguments,
    bool relaxed, std::size_t inputSize, std::size_t finalSize) {

    std::ostringstream output;
    output << "RPDS: " << std::filesystem::absolute(arguments[0]).lexically_normal().string() << '\n'
           << "Input RA: " << std::filesystem::absolute(arguments[1]).lexically_normal().string() << '\n'
           << "Validation: " << (relaxed ? "allow incoming initial transitions" : "strict") << '\n'
           << "Measured repetitions: " << samples.size() << '\n'
           << "Warm-up: 1 run per implementation (excluded)\n"
           << "Order: explicit first on odd runs, BDD first on even runs\n"
           << "Unit: milliseconds, elapsed time measured with steady_clock\n"
           << "Timed: algorithm call through return of the explicit result RA\n"
           << "Excluded: file I/O, result comparison, duplicate-candidate reconstruction\n"
           << "push_ms is included in saturation_ms; outside_phases_ms includes cleanup\n"
           << "MATCH (from, Phi::key(), to), state sets and acceptance; "
           << "input=" << inputSize << ", final=" << finalSize
           << ", rounds=" << samples.back().phases.rounds
           << ", peak_nodes=" << samples.back().phases.peakNodes << '\n'
           << "run,explicit_ms,bdd_ms,init_ms,saturation_ms,restoration_ms,push_ms,outside_phases_ms\n"
           << std::fixed << std::setprecision(6);
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const Sample& sample = samples[i];
        output << i + 1 << ',' << sample.explicitMs << ',' << sample.bddMs << ','
               << sample.phases.initializationMs << ',' << sample.phases.saturationMs << ','
               << sample.phases.restorationMs << ',' << sample.phases.pushMs << ','
               << sample.outsidePhasesMs() << '\n';
    }
    output << "metric,median_ms,min_ms,max_ms\n";
    printSummary(output, "explicit", samples, [](const Sample& s) { return s.explicitMs; });
    printSummary(output, "bdd", samples, [](const Sample& s) { return s.bddMs; });
    printSummary(output, "init", samples, [](const Sample& s) { return s.phases.initializationMs; });
    printSummary(output, "saturation", samples, [](const Sample& s) { return s.phases.saturationMs; });
    printSummary(output, "restoration", samples, [](const Sample& s) { return s.phases.restorationMs; });
    printSummary(output, "push", samples, [](const Sample& s) { return s.phases.pushMs; });
    printSummary(output, "outside_phases", samples, [](const Sample& s) { return s.outsidePhasesMs(); });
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
        std::filesystem::path outputDirectory;
        std::vector<std::string> arguments;
        for (int i = 1; i < argc; ++i) {
            const std::string argument = argv[i];
            if (argument == "--allow-incoming-initial") {
                relaxed = true;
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
                         " [--output-dir DIRECTORY] [--thesis-candidates]\n";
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
        const std::string report = timingReport(samples, arguments, relaxed, input.delta.size(), finalSize);
        std::cout << report;
        // All repetitions are complete. Reconstructing candidates, serialization,
        // and disk writes are outside every benchmark interval.
        saveTimingReport(report, outputDirectory);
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
