#pragma once

#include "RA.h"

#include <set>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>

namespace pre_comparison {

using Transition = std::tuple<int, std::string, int>;

inline std::set<Transition> transitions(const RA& automaton) {
    std::set<Transition> result;
    for (const auto& edge : automaton.delta) {
        result.emplace(edge.from, automaton.getPhi(edge.phi).key(), edge.to);
    }
    return result;
}

inline std::set<std::pair<int, std::string>> acceptingConditions(const RA& automaton) {
    std::set<std::pair<int, std::string>> result;
    for (const auto& condition : automaton.acceptingConditions) {
        result.emplace(condition.state, condition.relation.key());
    }
    return result;
}

inline void requireSameResult(const RA& explicitRA, const RA& bddRA) {
    if (explicitRA.k != bddRA.k || explicitRA.states != bddRA.states
        || explicitRA.initialStates != bddRA.initialStates || explicitRA.finalStates != bddRA.finalStates
        || acceptingConditions(explicitRA) != acceptingConditions(bddRA)) {
        throw std::runtime_error("the two results differ in register count, states, or acceptance");
    }
    const auto expected = transitions(explicitRA);
    const auto actual = transitions(bddRA);
    auto a = expected.begin();
    auto b = actual.begin();
    while (a != expected.end() && b != actual.end() && *a == *b) {
        ++a;
        ++b;
    }
    if (a != expected.end() || b != actual.end()) {
        const bool explicitOnly = b == actual.end() || (a != expected.end() && *a < *b);
        const auto& [from, guard, to] = explicitOnly ? *a : *b;
        throw std::runtime_error(std::string(explicitOnly ? "only explicit has " : "only BDD has ")
            + std::to_string(from) + " --" + guard + "--> " + std::to_string(to));
    }
}

} // namespace pre_comparison
