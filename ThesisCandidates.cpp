#include "ThesisCandidates.h"

#include "SaturationValidation.h"

#include <stdexcept>

RA reconstructThesisExperiment2Candidates(const RPDS& rpds, const RA& input) {
    validateInputs(rpds, input, true);
    if (rpds.k != 5 || rpds.rules.size() != 2U || input.delta.size() != 2U) {
        throw std::invalid_argument(
            "thesis Experiment 2 candidates require k=5, two RPDS rules and two input RA transitions");
    }

    const Rule* push = nullptr;
    const Rule* replace = nullptr;
    for (const Rule& rule : rpds.rules) {
        if (rule.kind() == RuleKind::Push) {
            push = &rule;
        } else if (rule.kind() == RuleKind::Replace) {
            replace = &rule;
        }
    }
    if (push == nullptr || replace == nullptr || replace->q2 != push->q1) {
        throw std::invalid_argument(
            "thesis Experiment 2 candidates require one push and one replace whose target is the push source");
    }

    const RATransition* first = nullptr;
    const RATransition* second = nullptr;
    for (std::size_t index = 0; index < input.delta.size(); ++index) {
        const RATransition& edge = input.delta[index];
        const RATransition& next = input.delta[1U - index];
        if (edge.from == push->q2 && edge.to == next.from) {
            if (first != nullptr) {
                throw std::invalid_argument(
                    "thesis Experiment 2 candidates require an unambiguous two-edge RA path");
            }
            first = &edge;
            second = &next;
        }
    }
    if (first == nullptr) {
        throw std::invalid_argument(
            "thesis Experiment 2 candidates require a two-edge RA path starting at the push target");
    }

    const Phi& pushGuard = rpds.getPhi(push->phi);
    const Phi& replaceGuard = rpds.getPhi(replace->phi);
    RA result = input;

    // 卒論の候補数を再構成する合成順。RA::addTransitionの集合化を通さず、
    // 各合成経路が返した候補をdeltaへ1行ずつ格納する。
    for (const Phi& middle : Phi::composePre(input.getPhi(first->phi), input.getPhi(second->phi))) {
        for (const Phi& candidate : Phi::composePre(pushGuard, middle)) {
            result.delta.push_back({push->q1, result.addPhi(candidate), second->to});
        }
    }

    // 範囲の終端を固定し、同じpush候補が複数回あれば、その都度replaceを合成する。
    const std::size_t pushEnd = result.delta.size();
    for (std::size_t index = input.delta.size(); index < pushEnd; ++index) {
        const Phi& candidate = result.getPhi(result.delta[index].phi);
        for (const Phi& replacement : Phi::composePre(replaceGuard, candidate)) {
            result.delta.push_back({replace->q1, result.addPhi(replacement), second->to});
        }
    }
    return result;
}
