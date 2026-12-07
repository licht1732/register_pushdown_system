#include "Algorithm.h"
#include "PreStarBDD.h"
#include "PreStarComparison.h"
#include "PreStarOutput.h"
#include "parser.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <filesystem>
#include <iomanip>
#include <iostream>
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
void printSummary(const char* label, const std::vector<Sample>& samples, F extract) {
    std::vector<double> values;
    for (const Sample& sample : samples) {
        values.push_back(extract(sample));
    }
    std::sort(values.begin(), values.end());
    const auto n = values.size();
    const double median = (values[(n - 1) / 2] + values[n / 2]) / 2;
    std::cout << label << ',' << median << ',' << values.front() << ',' << values.back() << '\n';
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
        std::cout << "MATCH (from, Phi::key(), to), state sets and acceptance; "
                  << "input=" << input.delta.size() << ", final=" << finalSize
                  << ", rounds=" << samples.back().phases.rounds
                  << ", peak_nodes=" << samples.back().phases.peakNodes << '\n'
                  << "run,explicit_ms,bdd_ms,init_ms,saturation_ms,restoration_ms,push_ms,outside_phases_ms\n"
                  << std::fixed << std::setprecision(6);
        for (std::size_t i = 0; i < samples.size(); ++i) {
            const Sample& s = samples[i];
            std::cout << i + 1 << ',' << s.explicitMs << ',' << s.bddMs << ','
                      << s.phases.initializationMs << ',' << s.phases.saturationMs << ','
                      << s.phases.restorationMs << ',' << s.phases.pushMs << ','
                      << s.outsidePhasesMs() << '\n';
        }
        std::cout << "metric,median_ms,min_ms,max_ms\n";
        printSummary("explicit", samples, [](const Sample& s) { return s.explicitMs; });
        printSummary("bdd", samples, [](const Sample& s) { return s.bddMs; });
        printSummary("init", samples, [](const Sample& s) { return s.phases.initializationMs; });
        printSummary("saturation", samples, [](const Sample& s) { return s.phases.saturationMs; });
        printSummary("restoration", samples, [](const Sample& s) { return s.phases.restorationMs; });
        printSummary("push", samples, [](const Sample& s) { return s.phases.pushMs; });
        printSummary("outside_phases", samples, [](const Sample& s) { return s.outsidePhasesMs(); });
        // All repetitions are complete. Reconstructing candidates, serialization,
        // and disk writes are outside every benchmark interval.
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
