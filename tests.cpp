#include "Algorithm.h"
#include "Phi.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

bool containsPhi(const std::vector<Phi>& values, const Phi& wanted) {
    for (const Phi& value : values) {
        if (value == wanted) {
            return true;
        }
    }
    return false;
}

bool containsTransition(const RA& automaton, int from, const Phi& phi, int to) {
    for (const RATransition& transition : automaton.delta) {
        if (transition.from == from && transition.to == to && automaton.getPhi(transition.phi) == phi) {
            return true;
        }
    }
    return false;
}

std::size_t countTransitionsBetween(const RA& automaton, int from, int to) {
    return static_cast<std::size_t>(std::count_if(
        automaton.delta.begin(),
        automaton.delta.end(),
        [from, to](const RATransition& transition) {
            return transition.from == from && transition.to == to;
        }));
}

// resultの遷移から、入力RAには同じ始点・同じ終点・同じ意味のPhiを持つ
// 遷移がなかったものだけを取り出す。Phiの数値IDはRAごとに異なり得るため、
// IDではなくgetPhi()で取得した同値関係そのものを比較する。
std::vector<RATransition> collectAddedTransitions(const RA& input, const RA& result) {
    std::vector<RATransition> added;
    for (const RATransition& transition : result.delta) {
        if (!containsTransition(
                input,
                transition.from,
                result.getPhi(transition.phi),
                transition.to)) {
            added.push_back(transition);
        }
    }
    return added;
}

// テスト内部では状態を整数で保持しているため、表示時だけ論文のp1、q3などへ戻す。
// 名前表にない状態にも対応できるよう、未登録の場合は整数をそのまま表示する。
std::string stateName(int state, const std::map<int, std::string>& stateNames) {
    const auto found = stateNames.find(state);
    return found == stateNames.end() ? std::to_string(state) : found->second;
}

// 1本の遷移を、Phi IDではなく {{x1,x'1}, ...} という同値類で表示する。
void printTransition(
    std::ostream& output,
    const RA& automaton,
    const RATransition& transition,
    const std::map<int, std::string>& stateNames) {

    output << stateName(transition.from, stateNames) << " --";
    automaton.getPhi(transition.phi).print(output);
    output << "--> " << stateName(transition.to, stateNames);
}

// 小規模テストでは、件数だけでなく入力と追加結果をすべて端末へ表示する。
// 飽和結果には入力遷移も残るため、「入力 + 追加」を見れば最終RAの内容が分かる。
std::vector<RATransition> showTransitionDifference(
    const std::string& title,
    const RA& input,
    const RA& result,
    const std::map<int, std::string>& stateNames) {

    const std::vector<RATransition> added = collectAddedTransitions(input, result);

    std::cout << "\n[" << title << "]\n";
    std::cout << "  Input transitions (" << input.delta.size() << "):\n";
    if (input.delta.empty()) {
        std::cout << "    (none)\n";
    }
    for (const RATransition& transition : input.delta) {
        std::cout << "    ";
        printTransition(std::cout, input, transition, stateNames);
        std::cout << '\n';
    }

    std::cout << "  Added transitions (" << added.size() << "):\n";
    if (added.empty()) {
        std::cout << "    (none)\n";
    }
    for (const RATransition& transition : added) {
        std::cout << "    ";
        printTransition(std::cout, result, transition, stateNames);
        std::cout << '\n';
    }
    std::cout << "  Final transition count: " << result.delta.size() << '\n';

    return added;
}

// RegisterRelationにはtopや更新前レジスタがなく、x1,...,xk間の同値関係だけがある。
// post*のpopで追加された受理条件を、Phiと同じ同値類形式で読めるように表示する。
void printRegisterRelation(std::ostream& output, const RegisterRelation& relation) {
    output << '{';
    std::set<int> visited;
    bool firstClass = true;
    for (int symbol = 0; symbol < relation.registerCount(); ++symbol) {
        if (visited.count(symbol) != 0U) {
            continue;
        }
        if (!firstClass) {
            output << ", ";
        }
        firstClass = false;
        output << '{';
        bool firstMember = true;
        for (int other = 0; other < relation.registerCount(); ++other) {
            if (!relation.sameClass(symbol, other)) {
                continue;
            }
            if (!firstMember) {
                output << ',';
            }
            firstMember = false;
            visited.insert(other);
            output << 'x' << (other + 1);
        }
        output << '}';
    }
    output << '}';
}

bool containsExactAcceptCondition(
    const RA& automaton,
    const AcceptCondition& wanted) {

    for (const AcceptCondition& condition : automaton.acceptingConditions) {
        if (condition.state == wanted.state && condition.relation == wanted.relation) {
            return true;
        }
    }
    return false;
}

// finalStatesは任意のレジスタ関係を受理する条件、acceptingConditionsは
// 特定のレジスタ同値関係だけを受理する条件なので、両者を分けて表示する。
void showAcceptConditionDifference(
    const std::string& title,
    const RA& input,
    const RA& result,
    const std::map<int, std::string>& stateNames) {

    std::vector<AcceptCondition> added;
    for (const AcceptCondition& condition : result.acceptingConditions) {
        if (!containsExactAcceptCondition(input, condition)) {
            added.push_back(condition);
        }
    }

    std::cout << "  " << title << "\n";
    std::cout << "    Wildcard final states: ";
    if (result.finalStates.empty()) {
        std::cout << "(none)";
    } else {
        bool first = true;
        for (const int state : result.finalStates) {
            if (!first) {
                std::cout << ", ";
            }
            first = false;
            std::cout << stateName(state, stateNames);
        }
    }
    std::cout << '\n';

    std::cout << "    Input exact conditions ("
              << input.acceptingConditions.size() << "):\n";
    if (input.acceptingConditions.empty()) {
        std::cout << "      (none)\n";
    }
    for (const AcceptCondition& condition : input.acceptingConditions) {
        std::cout << "      " << stateName(condition.state, stateNames) << " : ";
        printRegisterRelation(std::cout, condition.relation);
        std::cout << '\n';
    }

    std::cout << "    Added exact conditions (" << added.size() << "):\n";
    if (added.empty()) {
        std::cout << "      (none)\n";
    }
    for (const AcceptCondition& condition : added) {
        std::cout << "      " << stateName(condition.state, stateNames) << " : ";
        printRegisterRelation(std::cout, condition.relation);
        std::cout << '\n';
    }
    std::cout << "    Final exact-condition count: "
              << result.acceptingConditions.size() << '\n';
}

const char* ruleKindName(RuleKind kind) {
    switch (kind) {
    case RuleKind::Pop:
        return "pop";
    case RuleKind::Replace:
        return "replace";
    case RuleKind::Push:
        return "push";
    }
    return "unknown";
}

// Algorithm内部の差分worklist記録を表示する。既存の「結果差分」の表示とは
// 異なり、こちらは論文の1反復に対応するproductive stepを直接確認できる。
void showSaturationTrace(const std::string& title, const SaturationTrace& trace) {
    std::cout << "  " << title << "\n"
              << "    Input delta count       : " << trace.inputTransitions << '\n'
              << "    A0 delta count          : " << trace.initialTransitions << '\n'
              << "    Checked work items      : " << trace.checkedWorkItems << '\n'
              << "    Productive iterations   : " << trace.productiveSteps.size() << '\n'
              << "    Maximum pending items   : " << trace.maximumPendingWorkItems << '\n';

    for (std::size_t stepIndex = 0;
         stepIndex < trace.productiveSteps.size();
         ++stepIndex) {
        const SaturationStep& step = trace.productiveSteps[stepIndex];
        std::cout << "    h=" << stepIndex
                  << ": rule[" << step.ruleIndex << "] "
                  << ruleKindName(step.ruleKind) << ", premises=";
        if (step.premiseTransitionIndices.empty()) {
            std::cout << "(none)";
        } else {
            for (std::size_t index = 0;
                 index < step.premiseTransitionIndices.size();
                 ++index) {
                if (index != 0U) {
                    std::cout << ',';
                }
                std::cout << "delta[" << step.premiseTransitionIndices[index] << ']';
            }
        }
        std::cout << ", +delta=" << step.addedTransitions
                  << ", +Acc=" << step.addedAcceptingConditions << '\n';
    }
}

// 合成テストの結果を順番付きで表示する。空集合も明示するので、
// 「合成できなかった」ことを成功結果として確認できる。
void printPhiResults(const std::string& label, const std::vector<Phi>& values) {
    std::cout << "  " << label << " (" << values.size() << "):\n";
    if (values.empty()) {
        std::cout << "    (empty)\n";
        return;
    }
    for (std::size_t index = 0; index < values.size(); ++index) {
        std::cout << "    [" << (index + 1U) << "] ";
        values[index].print(std::cout);
        std::cout << '\n';
    }
}

using TransitionRoute = std::pair<int, int>;
using CandidateMultiplicities =
    std::map<TransitionRoute, std::map<std::string, std::size_t>>;

std::size_t candidateOccurrenceTotal(const CandidateMultiplicities& multiplicities) {
    std::size_t total = 0;
    for (const auto& routeEntry : multiplicities) {
        for (const auto& phiEntry : routeEntry.second) {
            total += phiEntry.second;
        }
    }
    return total;
}

std::size_t candidateOccurrenceTotal(
    const CandidateMultiplicities& multiplicities,
    const TransitionRoute& route) {

    std::size_t total = 0;
    const auto found = multiplicities.find(route);
    if (found != multiplicities.end()) {
        for (const auto& phiEntry : found->second) {
            total += phiEntry.second;
        }
    }
    return total;
}

std::size_t candidateOccurrenceCount(
    const CandidateMultiplicities& multiplicities,
    const TransitionRoute& route,
    const std::string& phiKey) {

    const auto foundRoute = multiplicities.find(route);
    if (foundRoute == multiplicities.end()) {
        return 0;
    }
    const auto foundPhi = foundRoute->second.find(phiKey);
    return foundPhi == foundRoute->second.end() ? 0U : foundPhi->second;
}

// 卒論実験2では候補の延べ数が19,373になるため、全件を標準出力すると確認しにくい。
// 端末には「卒論の数え方」「定義の条件適用後」「意味的重複排除後」を並べ、
// 実際にRAへ追加されたすべての遷移はテキストへ保存する。
std::vector<RATransition> showAndSaveAddedTransitions(
    const std::string& title,
    const std::string& reportFileName,
    const RA& input,
    const RA& result,
    const std::map<int, std::string>& stateNames,
    const CandidateMultiplicities& paperCandidateMultiplicities,
    const CandidateMultiplicities& filteredCandidateMultiplicities) {

    const std::vector<RATransition> added = collectAddedTransitions(input, result);
    std::map<TransitionRoute, std::size_t> routeCounts;
    for (const RATransition& transition : added) {
        ++routeCounts[{transition.from, transition.to}];
    }

    const std::filesystem::path reportPath =
        std::filesystem::absolute(std::filesystem::path(reportFileName));
    std::ofstream report(reportPath);
    require(report.is_open(), "could not create the experiment result report");

    report << title << '\n';
    report << "Input transitions: " << input.delta.size() << '\n';
    const std::size_t paperCandidateTotal =
        candidateOccurrenceTotal(paperCandidateMultiplicities);
    const std::size_t filteredCandidateTotal =
        candidateOccurrenceTotal(filteredCandidateMultiplicities);

    report << "Paper-counted occurrences (unfiltered, duplicates included): "
           << paperCandidateTotal << '\n';
    report << "Definition-filtered occurrences (duplicates included): "
           << filteredCandidateTotal << '\n';
    report << "Unique added transitions: " << added.size() << '\n';
    report << "Final transitions: " << result.delta.size() << "\n\n";

    report << "[Route summary]\n";
    for (const auto& entry : routeCounts) {
        report << stateName(entry.first.first, stateNames) << " -> "
               << stateName(entry.first.second, stateNames)
               << ": paper-counted="
               << candidateOccurrenceTotal(paperCandidateMultiplicities, entry.first)
               << ", definition-filtered="
               << candidateOccurrenceTotal(filteredCandidateMultiplicities, entry.first)
               << ", unique-added=" << entry.second << '\n';
    }

    report << "[Input transitions]\n";
    for (const RATransition& transition : input.delta) {
        printTransition(report, input, transition, stateNames);
        report << '\n';
    }

    report << "\n[Added transitions]\n";
    for (std::size_t index = 0; index < added.size(); ++index) {
        report << '[' << (index + 1U) << "] ";
        printTransition(report, result, added[index], stateNames);
        const std::string key = result.getPhi(added[index].phi).key();
        const TransitionRoute route = {added[index].from, added[index].to};
        report << "  key=" << key
               << "  paper-occurrences="
               << candidateOccurrenceCount(paperCandidateMultiplicities, route, key)
               << "  filtered-occurrences="
               << candidateOccurrenceCount(filteredCandidateMultiplicities, route, key)
               << '\n';
    }
    report.flush();
    require(static_cast<bool>(report), "could not write the experiment result report");

    std::cout << "\n[" << title << "]\n";
    std::cout << "  Input transitions : " << input.delta.size() << '\n';
    for (const auto& entry : routeCounts) {
        std::cout << "  Route "
                  << stateName(entry.first.first, stateNames) << " -> "
                  << stateName(entry.first.second, stateNames) << '\n';
        std::cout << "    Paper-counted          : "
                  << candidateOccurrenceTotal(paperCandidateMultiplicities, entry.first)
                  << '\n';
        std::cout << "    Definition-filtered    : "
                  << candidateOccurrenceTotal(filteredCandidateMultiplicities, entry.first)
                  << '\n';
        std::cout << "    Unique additions       : " << entry.second << '\n';

        // 同じ経路に何千本あっても、端末には最初の1本だけを例として表示する。
        const auto example = std::find_if(
            added.begin(),
            added.end(),
            [&](const RATransition& transition) {
                return transition.from == entry.first.first
                    && transition.to == entry.first.second;
            });
        if (example != added.end()) {
            std::cout << "    Example: ";
            printTransition(std::cout, result, *example, stateNames);
            std::cout << '\n';
        }
    }
    std::cout << "  Paper total       : " << paperCandidateTotal << '\n';
    std::cout << "  Filtered total    : " << filteredCandidateTotal << '\n';
    std::cout << "  Unique added      : " << added.size() << '\n';
    std::cout << "  Final transitions : " << result.delta.size() << '\n';
    std::cout << "  Full report       : " << reportPath.string() << "\n";

    return added;
}

std::vector<Phi> paperPhis() {
    return {
        Phi::fromClasses(2, {{0, 2}, {1}, {3, 4}}),
        Phi::fromClasses(2, {{0}, {1, 3}, {2, 4}}),
        Phi::fromClasses(2, {{0}, {1}, {2, 3, 4}}),
        Phi::fromClasses(2, {{0, 1, 4}, {2, 3}}),
        Phi::fromClasses(2, {{0, 2}, {1, 3}, {4}}),
        Phi::fromClasses(2, {{0, 2, 4}, {1, 3}}),
        Phi::fromClasses(2, {{0, 2}, {1, 3, 4}}),
        Phi::fromClasses(2, {{0, 2, 3}, {1, 4}}),
        Phi::fromClasses(2, {{0, 2, 3, 4}, {1}}),
        Phi::fromClasses(2, {{0, 2, 3}, {1}, {4}})
    };
}

void testPaperCompositions() {
    // IEICE論文 Example 3.1 と、卒論第5章のComp計算例をそのまま検証する。
    const std::vector<Phi> phi = paperPhis();
    const Phi inversePhi0 = phi[0].inverse();
    const auto middle = Phi::composeMiddle(inversePhi0, phi[0]);

    std::cout << "\n[IEICE Example 3.1: middle composition]\n";
    std::cout << "  Left  = inverse(phi0): ";
    inversePhi0.print(std::cout);
    std::cout << "\n  Right = phi0         : ";
    phi[0].print(std::cout);
    std::cout << '\n';
    printPhiResults("composeMiddle results", middle);

    require(middle.size() == 3U, "Example 3.1 middle composition must have three results");
    require(containsPhi(middle, phi[4]), "middle composition is missing phi4");
    require(containsPhi(middle, phi[5]), "middle composition is missing phi5");
    require(containsPhi(middle, phi[6]), "middle composition is missing phi6");

    std::cout << "\n[IEICE Example 3.1: right compositions]\n";
    std::cout << "  Common right operand phi2: ";
    phi[2].print(std::cout);
    std::cout << "\n  Common right operand phi3: ";
    phi[3].print(std::cout);
    std::cout << '\n';
    for (int index = 4; index <= 6; ++index) {
        const auto withPhi2 = Phi::composeRight(phi[static_cast<std::size_t>(index)], phi[2]);
        const auto withPhi3 = Phi::composeRight(phi[static_cast<std::size_t>(index)], phi[3]);

        std::cout << "  Source phi" << index << ": ";
        phi[static_cast<std::size_t>(index)].print(std::cout);
        std::cout << '\n';
        printPhiResults("composeRight(phi" + std::to_string(index) + ", phi2)", withPhi2);
        printPhiResults("composeRight(phi" + std::to_string(index) + ", phi3)", withPhi3);

        require(withPhi2.size() == 1U && withPhi2[0] == phi[2],
                "Example 3.1 right composition with phi2 is wrong");
        require(withPhi3.empty(),
                "Example 3.1 right composition with phi3 must be empty");
    }
    const bool inverseReturnsToOriginal = inversePhi0.inverse() == phi[0];
    std::cout << "  inverse(inverse(phi0)) == phi0: "
              << (inverseReturnsToOriginal ? "true" : "false") << '\n';
    require(inverseReturnsToOriginal, "inverse must be an involution");

    const Phi thesisFirst = Phi::fromClasses(3, {{0, 3, 5}, {1, 4}, {2, 6}});
    const Phi thesisSecond = Phi::fromClasses(3, {{0, 2, 5}, {1, 4, 6}, {3}});
    const Phi thesisExpected1 = Phi::fromClasses(3, {{0, 5}, {1, 4}, {2, 3, 6}});
    const Phi thesisExpected2 = Phi::fromClasses(3, {{0, 5}, {1, 4}, {2, 6}, {3}});
    const auto thesisComposition = Phi::composePre(thesisFirst, thesisSecond);

    std::cout << "\n[Thesis Chapter 5: Comp example]\n";
    std::cout << "  First Phi : ";
    thesisFirst.print(std::cout);
    std::cout << "\n  Second Phi: ";
    thesisSecond.print(std::cout);
    std::cout << '\n';
    printPhiResults("Comp results", thesisComposition);

    require(thesisComposition.size() == 2U,
            "the thesis Chapter 5 Comp example must have two results");
    require(containsPhi(thesisComposition, thesisExpected1),
            "the thesis Comp example is missing its first result");
    require(containsPhi(thesisComposition, thesisExpected2),
            "the thesis Comp example is missing its second result");
}

void testPrePop() {
    // 卒論 Algorithm 1, pop分岐が (p,phi0)->q を追加することを検証する。
    const Phi allEqual = Phi::fromClasses(1, {{0, 1, 2}});
    RPDS rpds(1);
    rpds.addState(0);
    rpds.addState(1);
    rpds.addPhi(0, allEqual);
    Rule pop;
    pop.q1 = 0;
    pop.phi = 0;
    pop.q2 = 1;
    rpds.addRule(pop);

    RA input(1);
    input.addInitialState(0);
    input.addInitialState(1);
    input.addState(2);
    input.addFinalState(2);
    input.addPhi(0, allEqual);
    input.addTransition({1, 0, 2});

    const RA result = Algorithm().preStar(rpds, input);
    const std::map<int, std::string> stateNames = {
        {0, "p"}, {1, "q"}, {2, "final"}
    };
    (void)showTransitionDifference(
        "pre* minimal pop (rule: p -> q, stack action: epsilon)",
        input,
        result,
        stateNames);

    require(containsTransition(result, 0, allEqual, 1),
            "pre* pop saturation did not add the paper's pop transition");
}

void testPreReplaceAndPush() {
    // pre*のreplace/push分岐をk=1の最小構成で個別に通す。
    const Phi keep = Phi::fromClasses(1, {{0, 1}, {2}});
    const Phi allEqual = Phi::fromClasses(1, {{0, 1, 2}});

    for (const bool pushCase : {false, true}) {
        RPDS rpds(1);
        rpds.addState(0);
        rpds.addState(1);
        rpds.addPhi(0, keep);
        Rule rule;
        rule.q1 = 0;
        rule.phi = 0;
        rule.q2 = 1;
        rule.gamma = pushCase ? std::vector<int>{0, 0} : std::vector<int>{0};
        rpds.addRule(rule);

        RA input(1);
        input.addInitialState(0);
        input.addInitialState(1);
        input.addState(2);
        input.addState(3);
        input.addFinalState(pushCase ? 3 : 2);
        input.addPhi(0, allEqual);
        input.addTransition({1, 0, 2});
        if (pushCase) {
            input.addTransition({2, 0, 3});
        }

        const RA result = Algorithm().preStar(rpds, input);
        const std::map<int, std::string> stateNames = pushCase
            ? std::map<int, std::string>{{0, "p"}, {1, "q"}, {2, "middle"}, {3, "final"}}
            : std::map<int, std::string>{{0, "p"}, {1, "q"}, {2, "final"}, {3, "unused"}};
        (void)showTransitionDifference(
            pushCase
                ? "pre* minimal push (rule: p -> q, stack action: x1 x1)"
                : "pre* minimal replace (rule: p -> q, stack action: x1)",
            input,
            result,
            stateNames);

        require(containsTransition(result, 0, keep, pushCase ? 3 : 2),
                pushCase ? "pre* push branch did not add its transition"
                         : "pre* replace branch did not add its transition");
    }
}

void testPostReplaceAndPopAcceptance() {
    // post*のreplace遷移追加と、pop時の受理条件追加を検証する。
    const Phi keep = Phi::fromClasses(1, {{0, 1}, {2}});
    const Phi allEqual = Phi::fromClasses(1, {{0, 1, 2}});

    RPDS replaceRpds(1);
    replaceRpds.addState(0);
    replaceRpds.addState(1);
    replaceRpds.addPhi(0, keep);
    Rule replace;
    replace.q1 = 0;
    replace.phi = 0;
    replace.q2 = 1;
    replace.gamma = {0};
    replaceRpds.addRule(replace);

    RA replaceInput(1);
    replaceInput.addInitialState(0);
    replaceInput.addInitialState(1);
    replaceInput.addState(2);
    replaceInput.addFinalState(2);
    replaceInput.addPhi(0, keep);
    replaceInput.addTransition({0, 0, 2});
    const RA replaceResult = Algorithm().postStar(replaceRpds, replaceInput);
    const std::map<int, std::string> stateNames = {
        {0, "p"}, {1, "q"}, {2, "final"}
    };
    (void)showTransitionDifference(
        "post* minimal replace (rule: p -> q, stack action: x1)",
        replaceInput,
        replaceResult,
        stateNames);
    showAcceptConditionDifference(
        "Accepting-condition difference:",
        replaceInput,
        replaceResult,
        stateNames);

    require(containsTransition(replaceResult, 1, allEqual, 2),
            "post* replace branch did not add its transition");

    RPDS popRpds(1);
    popRpds.addState(0);
    popRpds.addState(1);
    popRpds.addPhi(0, keep);
    Rule pop;
    pop.q1 = 0;
    pop.phi = 0;
    pop.q2 = 1;
    popRpds.addRule(pop);

    RA popInput(1);
    popInput.addInitialState(0);
    popInput.addInitialState(1);
    popInput.addState(2);
    popInput.addFinalState(2);
    popInput.addPhi(0, keep);
    popInput.addTransition({0, 0, 2});
    const RA popResult = Algorithm().postStar(popRpds, popInput);

    (void)showTransitionDifference(
        "post* minimal pop (rule: p -> q, stack action: epsilon)",
        popInput,
        popResult,
        stateNames);
    showAcceptConditionDifference(
        "Accepting-condition difference:",
        popInput,
        popResult,
        stateNames);

    require(popResult.hasAcceptCondition(1, keep.latter()),
            "post* pop branch did not add its accepting condition");
}

void testPostPaperExample() {
    // IEICE論文 Example 4.1を構成し、本文中のr5・r6が生成されることを確認する。
    const std::vector<Phi> phi = paperPhis();
    RPDS rpds(2);
    for (int state = 0; state <= 2; ++state) {
        rpds.addState(state);
    }
    rpds.addPhi(0, phi[0]);
    rpds.addPhi(1, phi[1]);
    Rule pop;
    pop.q1 = 0;
    pop.phi = 0;
    pop.q2 = 1;
    rpds.addRule(pop);
    Rule push;
    push.q1 = 1;
    push.phi = 1;
    push.q2 = 2;
    push.gamma = {0, 1};
    rpds.addRule(push);

    RA input(2);
    for (int state = 0; state <= 4; ++state) {
        input.addState(state);
    }
    for (int state = 0; state <= 2; ++state) {
        input.addInitialState(state);
    }
    input.addPhi(0, phi[0]);
    input.addPhi(2, phi[2]);
    input.addPhi(3, phi[3]);
    input.addTransition({0, 0, 3});
    input.addTransition({3, 2, 3});
    input.addTransition({3, 3, 4});
    input.addAcceptCondition(4, RegisterRelation::fromClasses(2, {{0, 1}}));

    const RA result = Algorithm().postStar(rpds, input);
    int middleState = -1;
    for (const RATransition& transition : result.delta) {
        if (transition.from == 2 && result.getPhi(transition.phi) == phi[5]) {
            middleState = transition.to;
            break;
        }
    }

    std::map<int, std::string> stateNames = {
        {0, "p0"}, {1, "p1"}, {2, "p2"}, {3, "q1"}, {4, "q2"}
    };
    if (middleState >= 0) {
        // 中間状態の整数値は実装が自動採番するので、論文と同じ役割名で表示する。
        stateNames[middleState] = "<push-middle>";
    }

    (void)showTransitionDifference(
        "IEICE Example 4.1 post*",
        input,
        result,
        stateNames);
    showAcceptConditionDifference(
        "Accepting-condition difference:",
        input,
        result,
        stateNames);

    const bool hasR5 = containsTransition(result, 1, phi[2], 3);
    const bool hasR6 = middleState >= 0
        && containsTransition(result, middleState, phi[7], 3);
    std::cout << "  Generated push middle state: "
              << (middleState >= 0 ? stateName(middleState, stateNames) : "(missing)")
              << '\n'
              << "  Required r5 present: " << (hasR5 ? "yes" : "no") << '\n'
              << "  Required r6 present: " << (hasR6 ? "yes" : "no") << '\n';

    require(hasR5,
            "post* example is missing r5 = (p1, phi2) -> q1");
    require(middleState >= 0, "post* example is missing the push scaffold transition");
    require(hasR6,
            "post* example is missing r6 = (<r1>, phi7) -> q1");
}

void testK3PartitionEnumerationRegression() {
    // k=3ではPhiが扱う記号数は2k+1=7。
    // 7要素の集合分割数Bell(7)=877をすべて重複なく列挙できることを確認する。
    // 以前は再帰中のvector再確保で走査中の参照が無効になり、未定義動作に
    // なっていたため、その直接的な回帰テストでもある。
    const std::vector<Phi> all = Phi::enumerateAllPhi(3);
    std::set<std::string> keys;
    for (const Phi& phi : all) {
        keys.insert(phi.key());
    }

    std::cout << "\n[k=3 Phi partition enumeration]\n"
              << "  Register count k       : 3\n"
              << "  Symbols (2k+1)         : 7\n"
              << "  Expected Bell(7)       : 877\n"
              << "  Enumerated Phi count   : " << all.size() << '\n'
              << "  Unique canonical keys  : " << keys.size() << '\n';
    // 877件すべてを端末へ流さず、列挙順の両端を代表例として表示する。
    if (!all.empty()) {
        std::cout << "  First example          : ";
        all.front().print(std::cout);
        std::cout << "\n  Last example           : ";
        all.back().print(std::cout);
        std::cout << '\n';
    }

    require(all.size() == 877U, "k=3 must have Bell(7)=877 equality types");
    require(keys.size() == all.size(), "k=3 Phi enumeration contains duplicates");
}

void testThesisK3Experiment1() {
    // 卒論第6章6.1「実験1」を直接構成する。
    // この入力RAは意図的に初期状態へ入る遷移を含むため、通常モードでは
    // 拒否され、実験再現モード（第3引数false）でのみ飽和処理を行う。
    constexpr int p1 = 0;
    constexpr int p2 = 1;
    constexpr int p3 = 2;
    constexpr int p4 = 3;
    constexpr int p5 = 4;
    constexpr int q1 = 5;
    constexpr int q2 = 6;
    constexpr int q3 = 7;
    constexpr int q4 = 8;
    constexpr int q5 = 9;

    const Phi phi1 = Phi::fromClasses(3, {{0, 1, 3}, {2, 4, 5, 6}});
    const Phi phi2 = Phi::fromClasses(3, {{0, 1, 3}, {2, 5}, {4, 6}});
    const Phi phi3 = Phi::fromClasses(3, {{0, 3}, {1, 4}, {2}, {5, 6}});
    const Phi phi4 = Phi::fromClasses(3, {{0, 3, 4}, {1}, {2, 5, 6}});
    const Phi phi5 = Phi::fromClasses(3, {{0, 3}, {1, 6}, {2, 4, 5}});
    const Phi phi6 = Phi::fromClasses(3, {{0, 4, 6}, {1, 2, 5}, {3}});
    const Phi phi7 = Phi::fromClasses(3, {{0}, {1, 4}, {2, 5}, {3, 6}});
    const Phi phi8 = Phi::fromClasses(3, {{0, 3}, {1, 4}, {2, 5, 6}});
    const Phi phi9 = Phi::fromClasses(3, {{0, 4, 6}, {1, 3}, {2, 5}});

    RPDS rpds(3);
    for (const int state : {p1, p2, p3, p4, p5, q1, q2, q4}) {
        rpds.addState(state);
    }
    rpds.addPhi(1, phi1);
    rpds.addPhi(2, phi2);
    rpds.addPhi(3, phi3);
    rpds.addPhi(4, phi4);

    Rule rule;
    rule.q1 = p1;
    rule.phi = 1;
    rule.q2 = q2;
    rule.gamma = {};
    rpds.addRule(rule);

    rule = {};
    rule.q1 = p2;
    rule.phi = 2;
    rule.q2 = q4;
    rule.gamma = {2};
    rpds.addRule(rule);

    rule = {};
    rule.q1 = p3;
    rule.phi = 3;
    rule.q2 = q1;
    rule.gamma = {1, 0};
    rpds.addRule(rule);

    rule = {};
    rule.q1 = p4;
    rule.phi = 4;
    rule.q2 = p1;
    rule.gamma = {2};
    rpds.addRule(rule);

    rule = {};
    rule.q1 = p5;
    rule.phi = 3;
    rule.q2 = p2;
    rule.gamma = {0};
    rpds.addRule(rule);

    RA input(3);
    for (int state = p1; state <= q5; ++state) {
        input.addState(state);
    }
    for (const int state : {p1, p2, p3, p4, p5, q1, q2, q4}) {
        input.addInitialState(state);
    }
    input.addFinalState(q2);
    input.addFinalState(q5);
    input.addPhi(5, phi5);
    input.addPhi(6, phi6);
    input.addPhi(7, phi7);
    input.addPhi(8, phi8);
    input.addPhi(9, phi9);
    input.addTransition({q1, 5, q2});
    input.addTransition({q2, 6, q1});
    input.addTransition({q3, 7, q4});
    input.addTransition({q4, 8, q5});
    input.addTransition({q1, 9, q3});

    bool strictModeRejected = false;
    std::string strictModeMessage;
    try {
        (void)Algorithm().preStar(rpds, input);
    } catch (const std::invalid_argument& error) {
        strictModeMessage = error.what();
        strictModeRejected = std::string(error.what()).find("initial state") != std::string::npos;
    }

    // 卒論自身が正当性保証の対象外と断った上で行っている動作実験を再現する。
    SaturationTrace trace;
    const RA result = Algorithm().preStar(rpds, input, false, &trace);

    const std::map<int, std::string> stateNames = {
        {p1, "p1"}, {p2, "p2"}, {p3, "p3"}, {p4, "p4"}, {p5, "p5"},
        {q1, "q1"}, {q2, "q2"}, {q3, "q3"}, {q4, "q4"}, {q5, "q5"}
    };
    std::cout << "\n[Thesis Experiment 1 validation mode]\n"
              << "  Default strict mode rejected input: "
              << (strictModeRejected ? "yes" : "no") << '\n';
    if (!strictModeMessage.empty()) {
        std::cout << "  Validation message: " << strictModeMessage << '\n';
    }
    std::cout << "  Saturation used relaxed reproduction mode: yes\n"
              << "  Note: this thesis input has transitions entering RPDS initial states.\n";
    (void)showTransitionDifference(
        "Thesis Experiment 1 (k=3 pre*)",
        input,
        result,
        stateNames);
    showSaturationTrace("Algorithm 1 worklist trace:", trace);

    const Phi phi10 = Phi::fromClasses(3, {{0, 1, 3}, {2, 5}, {4, 6}});
    const Phi phi11 = Phi::fromClasses(3, {{0, 4}, {1, 3}, {2}, {5, 6}});
    const Phi phi12 = Phi::fromClasses(3, {{0, 4}, {1}, {2, 3}, {5, 6}});
    const Phi phi13 = Phi::fromClasses(3, {{0, 4}, {1}, {2}, {3}, {5, 6}});
    const Phi phi14 = Phi::fromClasses(3, {{0, 3}, {1}, {2, 4, 5, 6}});

    require(strictModeRejected,
            "the thesis k=3 input must be rejected by the default strict validation");
    require(result.delta.size() == input.delta.size() + 6U,
            "the thesis k=3 example must add exactly six transitions");
    require(trace.checkedWorkItems == 6U && trace.productiveSteps.size() == 4U,
            "Experiment 1 must use six differential items with four productive iterations");
    require(containsTransition(result, p1, phi1, q2),
            "the thesis k=3 example is missing (p1,phi1)->q2");
    require(containsTransition(result, p2, phi10, q5),
            "the thesis k=3 example is missing (p2,phi10)->q5");
    require(containsTransition(result, p3, phi11, q1),
            "the thesis k=3 example is missing (p3,phi11)->q1");
    require(containsTransition(result, p3, phi12, q1),
            "the thesis k=3 example is missing (p3,phi12)->q1");
    require(containsTransition(result, p3, phi13, q1),
            "the thesis k=3 example is missing (p3,phi13)->q1");
    require(containsTransition(result, p4, phi14, q2),
            "the thesis k=3 example is missing (p4,phi14)->q2");
}

void testThesisK5Experiment2() {
    // 卒論第6章6.2「実験2」をそのまま構成する。
    // この実験の目的は、k=5で合成候補が増えたときに出力RAがどこまで
    // 大きくなるかを確認することである。卒論はp1->q3を529本、p2->q3を
    // 18,844本と報告しているが、下では候補の延べ数と一意な遷移数を分けて検証する。
    constexpr int p1 = 0;
    constexpr int p2 = 1;
    constexpr int q1 = 2;
    constexpr int q2 = 3;
    constexpr int q3 = 4;

    // k=5なので、内部添字は次の順番になる。
    //   0..4  = x1..x5
    //   5..9  = x'1..x'5
    //   10    = y(top)
    const Phi phi1 = Phi::fromClasses(
        5,
        {{0, 5}, {1, 10}, {2}, {3}, {4}, {6}, {7}, {8}, {9}});
    const Phi phi2 = Phi::fromClasses(
        5,
        {{0}, {1}, {2}, {3}, {4}, {5, 10}, {6}, {7}, {8}, {9}});
    const Phi phi3 = Phi::fromClasses(
        5,
        {{0, 5, 10}, {1}, {2}, {3}, {4}, {6}, {7}, {8}, {9}});
    const Phi phi4 = Phi::fromClasses(
        5,
        {{0, 5, 6}, {1}, {2}, {3}, {4}, {7}, {8}, {9}, {10}});

    RPDS rpds(5);
    for (const int state : {p1, p2, q1}) {
        rpds.addState(state);
    }
    rpds.addPhi(1, phi1);
    rpds.addPhi(2, phi2);

    // 論文のpush列「1 2」は1始まりなので、C++では {0, 1} とする。
    Rule push;
    push.q1 = p1;
    push.phi = 1;
    push.q2 = q1;
    push.gamma = {0, 1};
    rpds.addRule(push);

    // 同様に、論文のreplace列「2」はC++ではレジスタ添字1になる。
    // push規則を先に登録することで、同じ飽和処理中に作られたp1->q3も
    // この規則が利用できる。
    Rule replace;
    replace.q1 = p2;
    replace.phi = 2;
    replace.q2 = p1;
    replace.gamma = {1};
    rpds.addRule(replace);

    RA input(5);
    for (const int state : {p1, p2, q1, q2, q3}) {
        input.addState(state);
    }
    for (const int state : {p1, p2, q1}) {
        input.addInitialState(state);
    }
    input.addFinalState(q3);
    input.addPhi(3, phi3);
    input.addPhi(4, phi4);
    input.addTransition({q1, 3, q2});
    input.addTransition({q2, 4, q3});

    // 卒論の実装が数えた合成候補を、重複を残したまま再構成する。
    // 数学上のdeltaは集合なので、同じPhiを持つ候補は後でRAへ追加するときに
    // 1本へまとまる。両方の数を記録することで、卒論記載値との差を確認できる。
    std::vector<Phi> paperPhiNew1Occurrences;
    std::vector<Phi> phiNew1Occurrences;
    std::size_t pushEligiblePhi34 = 0;
    const std::vector<Phi> phi3Phi4 = Phi::composePre(phi3, phi4);
    for (const Phi& phi34 : phi3Phi4) {
        // 卒論に掲載された529は、Definition 3.4のPhi_new追加条件で
        // phi34を絞る前にすべて合成し、同じPhiの重複も数えると再現する。
        const std::vector<Phi> unfilteredCandidates = Phi::composePre(phi1, phi34);
        paperPhiNew1Occurrences.insert(
            paperPhiNew1Occurrences.end(),
            unfilteredCandidates.begin(),
            unfilteredCandidates.end());

        bool satisfiesPushCondition = true;
        for (int i = 0; i < 5; ++i) {
            if (phi34.sameClass(1, 5 + i) != phi4.sameClass(10, 5 + i)) {
                satisfiesPushCondition = false;
                break;
            }
        }
        if (!satisfiesPushCondition) {
            continue;
        }
        ++pushEligiblePhi34;

        const std::vector<Phi> candidates = Phi::composePre(phi1, phi34);
        phiNew1Occurrences.insert(
            phiNew1Occurrences.end(), candidates.begin(), candidates.end());
    }

    std::vector<Phi> phiNew2Occurrences;
    for (const Phi& phiNew1 : phiNew1Occurrences) {
        // replaceで積み直すレジスタ2がtopと同値の候補だけが利用できる。
        if (!phiNew1.sameClass(1, 10)) {
            continue;
        }
        const std::vector<Phi> candidates = Phi::composePre(phi2, phiNew1);
        phiNew2Occurrences.insert(
            phiNew2Occurrences.end(), candidates.begin(), candidates.end());
    }

    std::vector<Phi> paperPhiNew2Occurrences;
    for (const Phi& phiNew1 : paperPhiNew1Occurrences) {
        const std::vector<Phi> candidates = Phi::composePre(phi2, phiNew1);
        paperPhiNew2Occurrences.insert(
            paperPhiNew2Occurrences.end(), candidates.begin(), candidates.end());
    }

    CandidateMultiplicities paperCandidateMultiplicities;
    for (const Phi& phi : paperPhiNew1Occurrences) {
        ++paperCandidateMultiplicities[{p1, q3}][phi.key()];
    }
    for (const Phi& phi : paperPhiNew2Occurrences) {
        ++paperCandidateMultiplicities[{p2, q3}][phi.key()];
    }

    CandidateMultiplicities filteredCandidateMultiplicities;
    for (const Phi& phi : phiNew1Occurrences) {
        ++filteredCandidateMultiplicities[{p1, q3}][phi.key()];
    }
    for (const Phi& phi : phiNew2Occurrences) {
        ++filteredCandidateMultiplicities[{p2, q3}][phi.key()];
    }

    std::cout << "\n[Thesis Experiment 2 composition candidates]\n"
              << "  Comp(phi3, phi4)       : " << phi3Phi4.size() << '\n'
              << "  Push-condition matches : " << pushEligiblePhi34 << '\n'
              << "  Paper Phi_new1 count   : " << paperPhiNew1Occurrences.size() << '\n'
              << "  Paper Phi_new2 count   : " << paperPhiNew2Occurrences.size() << '\n'
              << "  Filtered occurrences 1 : " << phiNew1Occurrences.size() << '\n'
              << "  Filtered occurrences 2 : " << phiNew2Occurrences.size() << '\n';

    // 卒論に記載された529と18,844は、意味が同じPhiも別の合成経路から
    // 生成されるたびに数えた「候補の延べ数」と一致する。
    require(paperPhiNew1Occurrences.size() == 529U,
            "the thesis Experiment 2 must produce 529 p1 candidate occurrences");
    require(paperPhiNew2Occurrences.size() == 18844U,
            "the thesis Experiment 2 must produce 18,844 p2 candidate occurrences");
    require(phi3Phi4.size() == 73U && pushEligiblePhi34 == 34U,
            "the Experiment 2 push condition must retain 34 of 73 intermediate Phi values");
    require(phiNew1Occurrences.size() == 358U,
            "the Definition 3.4 filter must retain 358 p1 candidate occurrences");
    require(phiNew2Occurrences.size() == 10348U,
            "the filtered p1 candidates must produce 10,348 p2 candidate occurrences");

    SaturationTrace trace;
    const RA result = Algorithm().preStar(rpds, input, &trace);
    const std::map<int, std::string> stateNames = {
        {p1, "p1"}, {p2, "p2"}, {q1, "q1"}, {q2, "q2"}, {q3, "q3"}
    };

    // 件数の検証より先に実際の差分を保存する。期待値と違った場合でも、
    // 生成された遷移をレポートから調べられる。
    const std::vector<RATransition> added = showAndSaveAddedTransitions(
        "Thesis Experiment 2 (k=5 pre*)",
        "thesis_experiment2_added_transitions.txt",
        input,
        result,
        stateNames,
        paperCandidateMultiplicities,
        filteredCandidateMultiplicities);
    showSaturationTrace("Algorithm 1 worklist trace:", trace);

    std::size_t fromP1ToQ3 = 0;
    std::size_t fromP2ToQ3 = 0;
    for (const RATransition& transition : added) {
        if (transition.from == p1 && transition.to == q3) {
            ++fromP1ToQ3;
        } else if (transition.from == p2 && transition.to == q3) {
            ++fromP2ToQ3;
        } else {
            require(false, "the thesis Experiment 2 produced an unexpected added route");
        }
    }

    // 同じ同値関係を意味する候補を集合として重複排除すると、実際にRAへ
    // 追加されるのはp1から73本、p2から136本になる。
    require(paperCandidateMultiplicities.at({p1, q3}).size() == 73U,
            "the 529 p1 candidate occurrences must contain 73 unique Phi values");
    require(paperCandidateMultiplicities.at({p2, q3}).size() == 136U,
            "the 18,844 p2 candidate occurrences must contain 136 unique Phi values");
    require(filteredCandidateMultiplicities.at({p1, q3}).size() == 73U,
            "the push filter must preserve the 73 unique p1 Phi values");
    require(filteredCandidateMultiplicities.at({p2, q3}).size() == 136U,
            "the push filter must preserve the 136 unique p2 Phi values");
    require(fromP1ToQ3 == 73U,
            "semantic deduplication must add 73 transitions from p1 to q3");
    require(fromP2ToQ3 == 136U,
            "semantic deduplication must add 136 transitions from p2 to q3");
    require(added.size() == 209U,
            "semantic deduplication must add exactly 209 transitions");
    require(result.delta.size() == 211U,
            "the deduplicated Experiment 2 result must contain exactly 211 transitions");
    require(trace.checkedWorkItems == 74U && trace.productiveSteps.size() == 2U,
            "Experiment 2 must check 74 differential items and have two productive iterations");

    // 飽和前から存在した2本も失われていないことを確認する。
    require(containsTransition(result, q1, phi3, q2),
            "the thesis Experiment 2 lost the input transition q1--phi3->q2");
    require(containsTransition(result, q2, phi4, q3),
            "the thesis Experiment 2 lost the input transition q2--phi4->q3");
}

void testNewK3MultiRoundReplaceCase() {
    // 新規ケース: 規則を依存関係と逆順に置き、pre*が1周で打ち切らず
    // 新規遷移がなくなるまで反復することを検証する。
    constexpr int stateA = 20;
    constexpr int stateB = 21;
    constexpr int stateC = 22;
    constexpr int finalState = 23;

    // 全レジスタを保存し、x1だけがtopと等しい。x2とx3は互いにもtopにも異なる。
    const Phi stableX1Top = Phi::fromClasses(
        3,
        {{0, 3, 6}, {1, 4}, {2, 5}});

    const std::vector<Phi> selfComposition =
        Phi::composePre(stableX1Top, stableX1Top);
    std::cout << "\n[New k=3 fixture: Phi self-composition]\n"
              << "  Stable Phi: ";
    stableX1Top.print(std::cout);
    std::cout << '\n';
    printPhiResults("Comp(stable Phi, stable Phi)", selfComposition);
    require(selfComposition.size() == 1U && selfComposition[0] == stableX1Top,
            "the new k=3 fixture must be stable under pre composition");

    RPDS rpds(3);
    rpds.addState(stateA);
    rpds.addState(stateB);
    rpds.addState(stateC);
    rpds.addPhi(0, stableX1Top);

    // この規則を先に置く。1周目開始時にはstateBからの遷移がないので追加不能。
    Rule first;
    first.q1 = stateA;
    first.phi = 0;
    first.q2 = stateB;
    first.gamma = {0};
    rpds.addRule(first);

    // 1周目に、入力のstateC->finalStateを使ってstateB->finalStateを追加する。
    Rule second;
    second.q1 = stateB;
    second.phi = 0;
    second.q2 = stateC;
    second.gamma = {0};
    rpds.addRule(second);

    RA input(3);
    input.addInitialState(stateA);
    input.addInitialState(stateB);
    input.addInitialState(stateC);
    input.addState(finalState);
    input.addFinalState(finalState);
    input.addPhi(0, stableX1Top);
    input.addTransition({stateC, 0, finalState});

    const RA result = Algorithm().preStar(rpds, input);

    const std::map<int, std::string> stateNames = {
        {stateA, "A"}, {stateB, "B"}, {stateC, "C"}, {finalState, "final"}
    };
    (void)showTransitionDifference(
        "New k=3 multi-round replace case",
        input,
        result,
        stateNames);
    // Algorithm内部のログではなく、規則の依存関係から必要になる周回を説明する。
    std::cout << "  Saturation dependency:\n"
              << "    Round 1: C -> final lets rule B -> C add B -> final.\n"
              << "    Round 2: new B -> final lets rule A -> B add A -> final.\n"
              << "    Round 3: no new transition, so saturation stops.\n";

    require(result.delta.size() == 3U,
            "the new k=3 multi-round case must contain exactly three transitions");
    require(containsTransition(result, stateB, stableX1Top, finalState),
            "the new k=3 case did not add the first-round transition");
    require(containsTransition(result, stateA, stableX1Top, finalState),
            "the new k=3 case did not use the second saturation round");
}

void testProposedK3ChainBeforeFix() {
    // ユーザーが提示した修正前ケースを再現する。
    // Phiは x1,x2,x3,x1',x2',x3',y を 0,...,6 で表す。
    bool malformedPhi2Rejected = false;
    std::string validationMessage;
    try {
        // {{x1,x1',x2'},{x2',y},{x3,x3'}}:
        // x2'が2回現れ、x2が一度も現れない。
        (void)Phi::fromClasses(3, {{0, 3, 4}, {4, 6}, {2, 5}});
    } catch (const std::invalid_argument& error) {
        validationMessage = error.what();
        malformedPhi2Rejected =
            validationMessage.find("more than once") != std::string::npos;
    }

    std::cout << "\n[Proposed k=3 chain before fix: malformed phi2]\n"
              << "  Original phi2 rejected: "
              << (malformedPhi2Rejected ? "yes" : "no") << '\n';
    if (!validationMessage.empty()) {
        std::cout << "  Validation message: " << validationMessage << '\n';
    }
    require(malformedPhi2Rejected,
            "the original phi2 must be rejected because x2' occurs twice");

    constexpr int p1 = 30;
    constexpr int p2 = 31;
    constexpr int p3 = 32;
    constexpr int q1 = 33;
    constexpr int q3 = 34;

    const Phi originalPhi1 = Phi::fromClasses(
        3,
        {{0, 3}, {1, 4}, {2, 5}, {6}});
    // 形式エラーだけを直し、2回目の x2' を欠けていた x2 に戻す。
    const Phi structurallyValidPhi2 = Phi::fromClasses(
        3,
        {{0, 3, 4}, {1, 6}, {2, 5}});
    const Phi originalPhi3 = Phi::fromClasses(
        3,
        {{0, 1, 4}, {3, 6}, {2, 5}});

    require(!originalPhi1.sameClass(0, originalPhi1.topIndex()),
            "the before-fix phi1 must keep x1 different from y");
    require(!originalPhi3.sameClass(1, originalPhi3.topIndex()),
            "the before-fix phi3 must keep x2 different from y");

    RPDS rpds(3);
    for (const int state : {p1, p2, p3, q1}) {
        rpds.addState(state);
    }
    rpds.addPhi(1, originalPhi1);
    rpds.addPhi(2, structurallyValidPhi2);
    rpds.addPhi(3, originalPhi3);

    Rule rule;
    rule.q1 = p1;
    rule.phi = 1;
    rule.q2 = p2;
    rule.gamma = {};
    rpds.addRule(rule);

    rule = {};
    rule.q1 = p2;
    rule.phi = 2;
    rule.q2 = q1;
    rule.gamma = {1}; // 論文表記のレス2。
    rpds.addRule(rule);

    rule = {};
    rule.q1 = q1;
    rule.phi = 3;
    rule.q2 = p3;
    rule.gamma = {0}; // 論文表記のレス1。
    rpds.addRule(rule);

    RA input(3);
    for (const int state : {p1, p2, p3, q1}) {
        input.addInitialState(state);
    }
    input.addState(q3);
    input.addFinalState(q3);
    input.addPhi(1, originalPhi1);
    input.addTransition({p3, 1, q3});

    const RA result = Algorithm().preStar(rpds, input);
    const std::map<int, std::string> stateNames = {
        {p1, "p1"}, {p2, "p2"}, {p3, "p3"}, {q1, "q1"}, {q3, "q3"}
    };
    (void)showTransitionDifference(
        "Proposed k=3 chain before fix: only phi2 made well-formed",
        input,
        result,
        stateNames);

    require(result.delta.size() == 2U,
            "the before-fix case must retain the input transition and add only the pop transition");
    require(containsTransition(result, p1, originalPhi1, p2),
            "the before-fix case must still add the independent pop transition");
    require(countTransitionsBetween(result, q1, q3) == 0U,
            "q1->q3 must not be added while phi1 says x1 != y");
    require(countTransitionsBetween(result, p2, q3) == 0U,
            "p2->q3 must not be added when the q1 replace step cannot fire");

    // phi1まで直すとq1の規則は動くが、元のphi3ではx2 != yのため
    // p2の規則はまだ動かないことも個別に確認する。
    const Phi phi1WithX1Top = Phi::fromClasses(
        3,
        {{0, 3, 6}, {1, 4}, {2, 5}});

    RPDS partiallyFixedRpds(3);
    for (const int state : {p1, p2, p3, q1}) {
        partiallyFixedRpds.addState(state);
    }
    partiallyFixedRpds.addPhi(1, phi1WithX1Top);
    partiallyFixedRpds.addPhi(2, structurallyValidPhi2);
    partiallyFixedRpds.addPhi(3, originalPhi3);
    for (const Rule& currentRule : rpds.rules) {
        partiallyFixedRpds.addRule(currentRule);
    }

    RA partiallyFixedInput(3);
    for (const int state : {p1, p2, p3, q1}) {
        partiallyFixedInput.addInitialState(state);
    }
    partiallyFixedInput.addState(q3);
    partiallyFixedInput.addFinalState(q3);
    partiallyFixedInput.addPhi(1, phi1WithX1Top);
    partiallyFixedInput.addTransition({p3, 1, q3});

    const RA partiallyFixedResult =
        Algorithm().preStar(partiallyFixedRpds, partiallyFixedInput);
    (void)showTransitionDifference(
        "Proposed k=3 chain before fix: phi1 fixed but phi3 still has x2 != y",
        partiallyFixedInput,
        partiallyFixedResult,
        stateNames);

    require(countTransitionsBetween(partiallyFixedResult, q1, q3) > 0U,
            "fixing phi1 must allow q1->q3 to be derived");
    require(countTransitionsBetween(partiallyFixedResult, p2, q3) == 0U,
            "p2->q3 must remain absent while phi3 says x2 != y");
}

void testProposedK3ChainAfterFix() {
    // 解説で示した修正後のPhiを使い、2本のreplace規則が
    // pre*の飽和処理で順にRAへ取り込まれることを検証する。
    constexpr int p1 = 40;
    constexpr int p2 = 41;
    constexpr int p3 = 42;
    constexpr int q1 = 43;
    constexpr int q3 = 44;

    const Phi phi1 = Phi::fromClasses(
        3,
        {{0, 3, 6}, {1, 4}, {2, 5}});
    const Phi phi2 = Phi::fromClasses(
        3,
        {{0, 3, 4}, {1, 6}, {2, 5}});
    const Phi phi3 = Phi::fromClasses(
        3,
        {{0, 1, 4, 6}, {3}, {2, 5}});
    const Phi expectedP2First = Phi::fromClasses(
        3,
        {{0, 4}, {1, 3, 6}, {2, 5}});
    const Phi expectedP2Second = Phi::fromClasses(
        3,
        {{0, 4}, {1, 6}, {2, 5}, {3}});

    require(phi1.sameClass(0, phi1.topIndex()),
            "the fixed phi1 must say x1 = y for the q1 replace rule");
    require(phi3.sameClass(1, phi3.topIndex()),
            "the fixed phi3 must say x2 = y for the p2 replace rule");

    RPDS rpds(3);
    for (const int state : {p1, p2, p3, q1}) {
        rpds.addState(state);
    }
    rpds.addPhi(1, phi1);
    rpds.addPhi(2, phi2);
    rpds.addPhi(3, phi3);

    Rule rule;
    rule.q1 = p1;
    rule.phi = 1;
    rule.q2 = p2;
    rule.gamma = {};
    rpds.addRule(rule);

    rule = {};
    rule.q1 = p2;
    rule.phi = 2;
    rule.q2 = q1;
    rule.gamma = {1}; // 論文表記のレス2。
    rpds.addRule(rule);

    rule = {};
    rule.q1 = q1;
    rule.phi = 3;
    rule.q2 = p3;
    rule.gamma = {0}; // 論文表記のレス1。
    rpds.addRule(rule);

    RA input(3);
    for (const int state : {p1, p2, p3, q1}) {
        input.addInitialState(state);
    }
    input.addState(q3);
    input.addFinalState(q3);
    input.addPhi(1, phi1);
    input.addTransition({p3, 1, q3});

    const RA result = Algorithm().preStar(rpds, input);
    const std::map<int, std::string> stateNames = {
        {p1, "p1"}, {p2, "p2"}, {p3, "p3"}, {q1, "q1"}, {q3, "q3"}
    };
    const std::vector<RATransition> added = showTransitionDifference(
        "Proposed k=3 chain after fix",
        input,
        result,
        stateNames);

    require(containsTransition(result, p3, phi1, q3),
            "the fixed case must retain the original p3->q3 transition");
    require(containsTransition(result, p1, phi1, p2),
            "the fixed case must add the pop transition p1->p2");
    require(countTransitionsBetween(result, q1, q3) == 1U
                && containsTransition(result, q1, phi3, q3),
            "the fixed case must derive exactly the expected q1->q3 transition");
    require(countTransitionsBetween(result, p2, q3) == 2U,
            "the fixed case must derive exactly two p2->q3 transitions");
    require(containsTransition(result, p2, expectedP2First, q3),
            "the fixed case is missing the first expected p2->q3 equality type");
    require(containsTransition(result, p2, expectedP2Second, q3),
            "the fixed case is missing the second expected p2->q3 equality type");
    require(added.size() == 4U && result.delta.size() == 5U,
            "the fixed case must contain one input transition and four added transitions");
}

void testDifferentialSaturationWorklists() {
    // 最終結果だけでなく、差分worklistが「後から成立した前提」を両方向から
    // 発見できることを検証する。k=1なら等値関係が小さく、どの遷移が
    // どの反復で追加されたかを端末出力でも追いやすい。
    const Phi keep = Phi::fromClasses(1, {{0, 1}, {2}});
    const Phi allEqual = Phi::fromClasses(1, {{0, 1, 2}});

    {
        // pre* pushの1本目 q->middle がreplaceにより後から追加されるケース。
        // 2本目 middle->final はδ0に既にある。
        constexpr int p = 0;
        constexpr int q = 1;
        constexpr int source = 2;
        constexpr int middle = 3;
        constexpr int finalState = 4;

        RPDS rpds(1);
        for (const int state : {p, q, source}) {
            rpds.addState(state);
        }
        rpds.addPhi(0, keep);
        rpds.addPhi(1, allEqual);

        Rule push;
        push.q1 = p;
        push.phi = 0;
        push.q2 = q;
        push.gamma = {0, 0};
        rpds.addRule(push);

        Rule makeFirst;
        makeFirst.q1 = q;
        makeFirst.phi = 1;
        makeFirst.q2 = source;
        makeFirst.gamma = {0};
        rpds.addRule(makeFirst);

        RA input(1);
        for (const int state : {p, q, source}) {
            input.addInitialState(state);
        }
        input.addState(middle);
        input.addFinalState(finalState);
        input.addPhi(0, allEqual);
        input.addTransition({source, 0, middle});
        input.addTransition({middle, 0, finalState});

        SaturationTrace trace;
        const RA result = Algorithm().preStar(rpds, input, &trace);
        const std::map<int, std::string> names = {
            {p, "p"}, {q, "q"}, {source, "source"},
            {middle, "middle"}, {finalState, "final"}
        };
        (void)showTransitionDifference(
            "Differential pre*: first push edge is added later",
            input,
            result,
            names);
        showSaturationTrace("Algorithm 1 worklist trace:", trace);

        require(containsTransition(result, q, allEqual, middle),
                "pre* differential update did not create the late first edge");
        require(containsTransition(result, p, keep, finalState),
                "pre* did not revisit push dependencies for a late first edge");
        require(trace.productiveSteps.size() == 2U,
                "late-first pre* case must have replace then push as two productive iterations");
        require(trace.checkedWorkItems == 2U,
                "late-first pre* case must check only its two affected work items");
    }

    {
        // pre* pushの2本目 middle->final がreplaceにより後から追加されるケース。
        // q->middle はδ0にある。この入力は初期状態middleへ入るため、卒論実験1と
        // 同じ緩和検証モードを意図的に使う。
        constexpr int p = 0;
        constexpr int q = 1;
        constexpr int middle = 2;
        constexpr int source = 3;
        constexpr int finalState = 4;

        RPDS rpds(1);
        for (const int state : {p, q, middle, source}) {
            rpds.addState(state);
        }
        rpds.addPhi(0, keep);
        rpds.addPhi(1, allEqual);

        Rule push;
        push.q1 = p;
        push.phi = 0;
        push.q2 = q;
        push.gamma = {0, 0};
        rpds.addRule(push);

        Rule makeSecond;
        makeSecond.q1 = middle;
        makeSecond.phi = 1;
        makeSecond.q2 = source;
        makeSecond.gamma = {0};
        rpds.addRule(makeSecond);

        RA input(1);
        for (const int state : {p, q, middle, source}) {
            input.addInitialState(state);
        }
        input.addFinalState(finalState);
        input.addPhi(0, allEqual);
        input.addTransition({q, 0, middle});
        input.addTransition({source, 0, finalState});

        SaturationTrace trace;
        const RA result = Algorithm().preStar(rpds, input, false, &trace);
        const std::map<int, std::string> names = {
            {p, "p"}, {q, "q"}, {middle, "middle"},
            {source, "source"}, {finalState, "final"}
        };
        (void)showTransitionDifference(
            "Differential pre*: second push edge is added later",
            input,
            result,
            names);
        showSaturationTrace("Algorithm 1 worklist trace:", trace);

        require(containsTransition(result, middle, allEqual, finalState),
                "pre* differential update did not create the late second edge");
        require(containsTransition(result, p, keep, finalState),
                "pre* did not revisit push dependencies for a late second edge");
        require(trace.productiveSteps.size() == 2U,
                "late-second pre* case must have replace then push as two productive iterations");
        require(trace.checkedWorkItems == 2U,
                "late-second pre* case must check only its two affected work items");
    }

    {
        // post*ではpushのLine 2 scaffoldをpopのr1として使い、push反復で
        // scaffoldの後ろにr2が追加された後にpop合成できることを確認する。
        constexpr int source = 0;
        constexpr int pushedState = 1;
        constexpr int popTarget = 2;
        constexpr int finalState = 3;

        RPDS rpds(1);
        for (const int state : {source, pushedState, popTarget}) {
            rpds.addState(state);
        }
        rpds.addPhi(0, allEqual);

        Rule push;
        push.q1 = source;
        push.phi = 0;
        push.q2 = pushedState;
        push.gamma = {0, 0};
        rpds.addRule(push);

        Rule pop;
        pop.q1 = pushedState;
        pop.phi = 0;
        pop.q2 = popTarget;
        rpds.addRule(pop);

        RA input(1);
        for (const int state : {source, pushedState, popTarget}) {
            input.addInitialState(state);
        }
        input.addFinalState(finalState);
        input.addPhi(0, allEqual);
        input.addTransition({source, 0, finalState});

        SaturationTrace trace;
        const RA result = Algorithm().postStar(rpds, input, &trace);
        const int scaffoldState = 4;
        const std::map<int, std::string> names = {
            {source, "source"}, {pushedState, "pushed"},
            {popTarget, "pop-target"}, {finalState, "final"},
            {scaffoldState, "<push-middle>"}
        };
        (void)showTransitionDifference(
            "Differential post*: pop second edge is added later",
            input,
            result,
            names);
        showSaturationTrace("Algorithm 2 worklist trace:", trace);

        require(trace.initialTransitions == input.delta.size() + 1U,
                "post* A0 must contain exactly one push scaffold in this case");
        require(containsTransition(result, scaffoldState, allEqual, finalState),
                "post* push did not add the edge after its scaffold");
        require(containsTransition(result, popTarget, allEqual, finalState),
                "post* pop did not consume a second edge added after A0");
        require(trace.productiveSteps.size() == 2U,
                "late-second post* case must have push then pop as two productive iterations");
        require(trace.checkedWorkItems == 2U,
                "late-second post* case must check only its two affected work items");
    }

    {
        // replaceで後から追加されたr1をpopが受理条件へ伝播するケース。
        constexpr int source = 0;
        constexpr int replacedState = 1;
        constexpr int popTarget = 2;
        constexpr int finalState = 3;

        RPDS rpds(1);
        for (const int state : {source, replacedState, popTarget}) {
            rpds.addState(state);
        }
        rpds.addPhi(0, allEqual);

        Rule replace;
        replace.q1 = source;
        replace.phi = 0;
        replace.q2 = replacedState;
        replace.gamma = {0};
        rpds.addRule(replace);

        Rule pop;
        pop.q1 = replacedState;
        pop.phi = 0;
        pop.q2 = popTarget;
        rpds.addRule(pop);

        RA input(1);
        for (const int state : {source, replacedState, popTarget}) {
            input.addInitialState(state);
        }
        input.addFinalState(finalState);
        input.addPhi(0, allEqual);
        input.addTransition({source, 0, finalState});

        SaturationTrace trace;
        const RA result = Algorithm().postStar(rpds, input, &trace);
        const std::map<int, std::string> names = {
            {source, "source"}, {replacedState, "replaced"},
            {popTarget, "pop-target"}, {finalState, "final"}
        };
        (void)showTransitionDifference(
            "Differential post*: pop first edge is added later",
            input,
            result,
            names);
        showAcceptConditionDifference(
            "Accepting-condition difference:",
            input,
            result,
            names);
        showSaturationTrace("Algorithm 2 worklist trace:", trace);

        require(containsTransition(result, replacedState, allEqual, finalState),
                "post* replace did not add the later pop first edge");
        require(result.hasAcceptCondition(popTarget, allEqual.latter()),
                "post* pop did not propagate acceptance from a later first edge");
        require(trace.productiveSteps.size() == 2U,
                "post* acceptance case must have replace then pop as two productive iterations");
        require(trace.checkedWorkItems == 2U,
                "post* acceptance case must check only its two affected work items");
        require(trace.productiveSteps.back().addedAcceptingConditions == 1U,
                "the second productive post* iteration must add one accepting condition");
    }
}

struct TestCase {
    const char* name;
    void (*run)();
};

const std::vector<TestCase>& allTestCases() {
    static const std::vector<TestCase> cases = {
        {"paper_compositions", &testPaperCompositions},
        {"pre_pop", &testPrePop},
        {"pre_replace_push", &testPreReplaceAndPush},
        {"post_replace_pop", &testPostReplaceAndPopAcceptance},
        {"post_paper_example", &testPostPaperExample},
        {"k3_partition_enumeration", &testK3PartitionEnumerationRegression},
        {"thesis_experiment1", &testThesisK3Experiment1},
        {"thesis_experiment2", &testThesisK5Experiment2},
        {"k3_multi_round_replace", &testNewK3MultiRoundReplaceCase},
        {"k3_chain_before_fix", &testProposedK3ChainBeforeFix},
        {"k3_chain_after_fix", &testProposedK3ChainAfterFix},
        {"differential_saturation", &testDifferentialSaturationWorklists}
    };
    return cases;
}

} // namespace

int main(int argumentCount, char* arguments[]) {
    try {
        if (argumentCount > 2) {
            throw std::invalid_argument("usage: rpds_tests [test-name]");
        }

        const std::string selected = argumentCount == 2 ? arguments[1] : "";
        bool found = false;
        for (const TestCase& testCase : allTestCases()) {
            if (!selected.empty() && selected != testCase.name) {
                continue;
            }
            found = true;
            testCase.run();
            std::cout << "[PASS] " << testCase.name << '\n';
        }

        if (!found) {
            throw std::invalid_argument("unknown test name: " + selected);
        }
        std::cout << "All RPDS reproduction tests passed.\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << "test failure: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
