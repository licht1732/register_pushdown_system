#pragma once

// Optional output for rpds_pre_compare. Never called inside the benchmark loop.
#include "Algorithm.h"
#include "PreStarBDD.h"
#include "PreStarComparison.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <numeric>
#include <set>
#include <stdexcept>

namespace experiments {
using Timer = std::chrono::steady_clock;

inline std::ofstream csv(const std::filesystem::path& file) {
    std::ofstream stream;
    stream.exceptions(std::ios::failbit | std::ios::badbit);
    stream.open(file);
    stream << std::fixed << std::setprecision(9);
    return stream;
}

inline std::size_t guards(const RA& ra) {
    std::set<std::string> keys;
    for (const auto& t : ra.delta) keys.insert(ra.getPhi(t.phi).key());
    return keys.size();
}

// The outer clock is amortized across full calls. Each phase still needs its
// own timestamps because initialization/restoration alternate with saturation.
inline void shortBatches(const std::filesystem::path& dir, const RPDS& rpds,
                         const RA& input, bool strict, const RA& reference) {
    auto output = csv(dir / "batches.csv");
    output << "batch,implementation,calls,wall_ms,mean_saturation_ms\n";
    auto samples = csv(dir / "batch_phases.csv");
    samples << "batch,implementation,call,saturation_ms\n";
    constexpr int count = 32;
    for (int batch = 1; batch <= 7; ++batch) {
        for (int order = 0; order < 2; ++order) {
            const bool bdd = (batch + order) % 2 == 0;
            const auto name = bdd ? "bdd" : "explicit";
            std::vector<RA> results(count);
            std::vector<double> phases(count);
            const auto begin = Timer::now();
            for (int i = 0; i < count; ++i) {
                if (bdd) {
                    BDDMetrics m;
                    results[i] = preStarBDD(rpds, input, strict, &m);
                    phases[i] = m.saturationMs;
                } else {
                    ExplicitMetrics m;
                    results[i] = Algorithm{}.preStar(rpds, input, strict, nullptr, &m);
                    phases[i] = m.saturationMs;
                }
            }
            const std::chrono::duration<double, std::milli> elapsed = Timer::now() - begin;
            for (int i = 0; i < count; ++i) {
                pre_comparison::requireSameResult(reference, results[i]);
                samples << batch << ',' << name << ',' << i + 1 << ',' << phases[i] << '\n';
            }
            output << batch << ',' << name << ',' << count << ',' << elapsed.count() << ','
                   << std::accumulate(phases.begin(), phases.end(), 0.0) / count << '\n';
        }
    }
    output.close();
    samples.close();
}

inline void saveDiagnostics(const std::filesystem::path& dir, const RPDS& rpds,
                            const RA& input, bool strict, const RA& result,
                            const BDDMetrics& measured, bool shortPhase) {
    ExplicitDetails e;
    BDDDetails b;
    pre_comparison::requireSameResult(result, Algorithm{}.preStarDetailed(rpds, input, strict, e));
    pre_comparison::requireSameResult(result, preStarBDDDetailed(rpds, input, strict, b));
    const auto& trace = e.trace;
    const auto added = result.delta.size() - input.delta.size();
    if (e.pendingSizes.size() != trace.checkedWorkItems || e.candidates < added ||
        e.cacheHits + e.cacheMisses != e.compositionRequests || b.rounds.size() != measured.rounds)
        throw std::logic_error("diagnostics disagree with saturation");

    auto queue = csv(dir / "worklist.csv");
    queue << "item,pending_before_pop\n";
    for (std::size_t i = 0; i < e.pendingSizes.size(); ++i)
        queue << i + 1 << ',' << e.pendingSizes[i] << '\n';
    queue.close();

    auto rounds = csv(dir / "rounds.csv");
    rounds << "round,delta_transitions,added_transitions,total_transitions,nodes,elapsed_ms\n";
    std::size_t delta = b.initialTransitions, total = delta;
    for (std::size_t i = 0; i < b.rounds.size(); ++i) {
        const auto& r = b.rounds[i];
        total += r.addedTransitions;
        if (r.deltaTransitions != delta || r.totalTransitions != total)
            throw std::logic_error("inconsistent BDD transition counts");
        delta = r.addedTransitions;
        rounds << i + 1 << ',' << r.deltaTransitions << ',' << delta << ',' << total << ','
               << r.nodes << ',' << r.elapsedMs << '\n';
    }
    rounds.close();
    if (delta != 0 || total != result.delta.size())
        throw std::logic_error("final BDD count differs from RA");

    std::size_t pop = 0, replace = 0, push = 0;
    for (const auto& rule : rpds.rules) {
        switch (rule.kind()) {
        case RuleKind::Pop: ++pop; break;
        case RuleKind::Replace: ++replace; break;
        case RuleKind::Push: ++push; break;
        }
    }
    std::vector<double> clockGaps(4097);
    auto before = Timer::now();
    for (double& gap : clockGaps) {
        const auto now = Timer::now();
        gap = std::chrono::duration<double, std::nano>(now - before).count();
        before = now;
    }
    std::sort(clockGaps.begin(), clockGaps.end());
    auto out = csv(dir / "details.csv");
    out << "metric,value\n";
    auto field = [&](const char* key, auto value) { out << key << ',' << value << '\n'; };
    field("k", input.k);
    field("rpds_states", rpds.states.size());
    field("rules", rpds.rules.size());
    field("pop", pop);
    field("replace", replace);
    field("push", push);
    field("ra_states", input.states.size());
    field("input_transitions", input.delta.size());
    field("input_guards", guards(input));
    field("checked", trace.checkedWorkItems);
    field("Winitial", e.pendingSizes.empty() ? 0 : e.pendingSizes.front());
    field("Wmax", trace.maximumPendingWorkItems);
    if (e.pendingSizes.empty()) field("Wavg", "N/A");
    else field("Wavg", std::accumulate(e.pendingSizes.begin(), e.pendingSizes.end(), 0.0)
                        / e.pendingSizes.size());
    field("matched", e.matchedWorkItems);
    field("unmatched", trace.checkedWorkItems - e.matchedWorkItems);
    field("composition_requests", e.compositionRequests);
    field("compose_calls", e.cacheMisses);
    field("cache_hits", e.cacheHits);
    field("cache_misses", e.cacheMisses);
    field("N", e.candidates);
    field("U", added);
    field("duplicates", e.candidates - added);
    field("productive", trace.productiveSteps.size());
    field("R", b.rounds.size());
    field("bdd_initial", b.initialTransitions);
    field("peak_nodes", measured.peakNodes);
    field("final_nodes", b.finalNodes);
    field("M", result.delta.size());
    field("final_guards", guards(result));
    field("match", 1);
    field("clock_tick_ns", 1e9 * Timer::period::num / Timer::period::den);
    field("clock_gap_median_ns", clockGaps[clockGaps.size() / 2]);
    const auto positive = std::upper_bound(clockGaps.begin(), clockGaps.end(), 0.0);
    if (positive != clockGaps.end()) field("clock_min_positive_ns", *positive);
    else field("clock_min_positive_ns", "N/A");
    field("short_phase", shortPhase ? 1 : 0);
    out.close();
    if (shortPhase) shortBatches(dir, rpds, input, strict, result);
}
} // namespace experiments
