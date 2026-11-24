#include "Algorithm.h"
#include "PreStarBDD.h"
#include "PreStarComparison.h"
#include "parser.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string_view>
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

Sample runPair(const RPDS& rpds, const RA& input, bool strict, bool bddFirst, std::size_t& size) {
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
        const bool relaxed = argc > 1 && std::string_view(argv[1]) == "--allow-incoming-initial";
        const int pos = relaxed ? 2 : 1;
        if (argc < pos + 2 || argc > pos + 3) {
            std::cerr << "Usage: rpds_pre_compare [--allow-incoming-initial] RPDS RA [repetitions]\n";
            return 2;
        }
        int repetitions = 9;
        if (argc == pos + 3) {
            const std::string_view count(argv[pos + 2]);
            const auto end = count.data() + count.size();
            const auto parsed = std::from_chars(count.data(), end, repetitions);
            if (parsed.ec != std::errc{} || parsed.ptr != end || repetitions <= 0) {
                throw std::invalid_argument("repetitions must be a positive integer");
            }
        }

        const Parser parser;
        const RPDS rpds = parser.loadRPDS(argv[pos]);
        const RA input = parser.loadRA(argv[pos + 1]);
        std::size_t finalSize = 0;
        runPair(rpds, input, !relaxed, true, finalSize); // Warm up both implementations.
        std::vector<Sample> samples;
        for (int i = 0; i < repetitions; ++i) {
            samples.push_back(runPair(rpds, input, !relaxed, i % 2 != 0, finalSize));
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
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << '\n';
        return 1;
    }
}
