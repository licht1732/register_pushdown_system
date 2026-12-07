#include "Algorithm.h"
#include "Phi.h"
#include "parser.h"
#include "ThesisCandidates.h"
#ifdef RPDS_WITH_CUDD
#include "PreStarBDD.h"
#include "PreStarOutput.h"
#endif

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// 通常はCMakeLists.txtがビルド時に絶対パスを渡す。
// CMakeを使わない直接コンパイルや、CMake設定を読めないエディタでも
// 未定義にならないように既定値を用意する。既に定義されていれば上書きしない。
// この既定値で実行するときは、testdataがあるプロジェクト直下で実行する。
#ifndef RPDS_TEST_DATA_DIR
#define RPDS_TEST_DATA_DIR "testdata"
#endif

#ifndef RPDS_TEST_OUTPUT_DIR
#define RPDS_TEST_OUTPUT_DIR "test-output"
#endif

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


struct FileTestInput {
    std::string name;
    RPDS rpds;
    RA ra;
};

std::filesystem::path testDataPath(const std::string& relative) {
    return std::filesystem::u8path(RPDS_TEST_DATA_DIR) / relative;
}

std::filesystem::path testOutputPath(const std::string& name) {
    const auto directory = std::filesystem::u8path(RPDS_TEST_OUTPUT_DIR) / name;
    std::filesystem::create_directories(directory);
    return directory;
}

// ファイルがテスト入力の原本。テスト実行時にC++から入力を再生成しない。
FileTestInput loadTestInput(const std::string& name) {
    const Parser parser;
    const auto directory = testDataPath(name);
    std::cout << "\n[Encoded input: " << name << "]\n"
              << "  RPDS: " << (directory / "rpds.txt").string() << '\n'
              << "  RA  : " << (directory / "ra.txt").string() << '\n';
    return {name, parser.loadRPDS(directory / "rpds.txt"),
            parser.loadRA(directory / "ra.txt")};
}

// 出力時にPhi IDを再採番するため、IDではなく等値関係の意味で比較する。
void requireSameRA(const RA& expected, const RA& actual, const std::string& context) {
    require(expected.k == actual.k && expected.states == actual.states
                && expected.initialStates == actual.initialStates
                && expected.finalStates == actual.finalStates,
            context + ": register count or state sets differ");
    require(expected.delta.size() == actual.delta.size(),
            context + ": transition counts differ");
    for (const RATransition& transition : expected.delta) {
        require(containsTransition(
                    actual, transition.from, expected.getPhi(transition.phi), transition.to),
                context + ": missing " + std::to_string(transition.from) + " -- "
                    + expected.getPhi(transition.phi).key() + " --> "
                    + std::to_string(transition.to));
    }
    require(expected.acceptingConditions.size() == actual.acceptingConditions.size(),
            context + ": accepting-condition counts differ");
    for (const AcceptCondition& condition : expected.acceptingConditions) {
        require(containsExactAcceptCondition(actual, condition),
                context + ": missing an exact accepting condition");
    }
    std::multiset<std::string> expectedPhis;
    std::multiset<std::string> actualPhis;
    for (const auto& entry : expected.phis) {
        expectedPhis.insert(entry.second.key());
    }
    for (const auto& entry : actual.phis) {
        actualPhis.insert(entry.second.key());
    }
    require(expectedPhis == actualPhis, context + ": registered Phi tables differ");
}

void saveAndCheckRA(const RA& automaton, const std::filesystem::path& path) {
    const Parser parser;
    parser.saveRA(automaton, path);
    requireSameRA(automaton, parser.loadRA(path), "encoded RA round trip");
}

void requireSameTransitionSequence(
    const RA& expectedGuards,
    const std::vector<RATransition>& expected,
    const RA& actualGuards,
    const std::vector<RATransition>& actual,
    const std::string& context) {

    require(expected.size() == actual.size(), context + ": occurrence counts differ");
    for (std::size_t index = 0; index < expected.size(); ++index) {
        const RATransition& before = expected[index];
        const RATransition& after = actual[index];
        require(before.from == after.from && before.to == after.to
                    && expectedGuards.getPhi(before.phi) == actualGuards.getPhi(after.phi),
                context + ": occurrence " + std::to_string(index) + " differs");
    }
}

#ifdef RPDS_WITH_CUDD
// loadRA normalizes Delta to a set. Inspect the text to test occurrence order
// and multiplicities while using the loaded Phi table to interpret local IDs.
std::vector<RATransition> readEncodedTransitionRows(const std::filesystem::path& path) {
    std::ifstream stream(path);
    require(static_cast<bool>(stream), "cannot read encoded transition rows");
    std::vector<RATransition> rows;
    std::string line;
    bool inDelta = false;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line == "Delta:") {
            inDelta = true;
            continue;
        }
        if (line.find(':') != std::string::npos) {
            inDelta = false;
        }
        if (!inDelta || line.empty() || line.front() == '#') {
            continue;
        }
        RATransition transition;
        std::istringstream row(line);
        require(static_cast<bool>(row >> transition.from >> transition.phi >> transition.to),
                "malformed serialized transition");
        std::string extra;
        require(!(row >> extra), "extra field in serialized transition");
        rows.push_back(transition);
    }
    return rows;
}
#endif

// 結果全体と追加差分を、どちらも再読み込み可能な卒論形式で保存する。
// added.ra.txtのFは空（Fは飽和中に増えない）。Accは新規条件だけを保存する。
// added単体は飽和結果全体を表すRAではない点に注意する。
void saveTestOutput(const FileTestInput& test, const RA& result) {
    const auto directory = testOutputPath(test.name);
    saveAndCheckRA(result, directory / "result.ra.txt");
    RA added(result.k);
    added.states = result.states;
    added.initialStates = result.initialStates;
    for (const RATransition& transition : collectAddedTransitions(test.ra, result)) {
        const int phiId = added.addPhi(result.getPhi(transition.phi));
        added.addTransition({transition.from, phiId, transition.to});
    }
    for (const AcceptCondition& condition : result.acceptingConditions) {
        if (!containsExactAcceptCondition(test.ra, condition)) {
            added.addAcceptCondition(condition.state, condition.relation);
        }
    }
    saveAndCheckRA(added, directory / "added.ra.txt");
    std::cout << "  Encoded result: " << (directory / "result.ra.txt").string() << '\n'
              << "  Encoded additions: " << (directory / "added.ra.txt").string() << '\n';
}

RA runPreTest(const FileTestInput& test, bool strict = true, SaturationTrace* trace = nullptr) {
    RA result = Algorithm().preStar(test.rpds, test.ra, strict, trace);
#ifdef RPDS_WITH_CUDD
    const RA symbolic = preStarBDD(test.rpds, test.ra, strict);
    requireSameRA(result, symbolic, "BDD vs explicit (" + test.name + ")");
#endif
    saveTestOutput(test, result);
    return result;
}

RA runPostTest(const FileTestInput& test, SaturationTrace* trace = nullptr) {
    RA result = Algorithm().postStar(test.rpds, test.ra, trace);
    saveTestOutput(test, result);
    return result;
}

// 合成・列挙の単体テストには遷移がないため、空のQ/P/F/DeltaとPhi表を保存する。
void savePhiResults(const std::string& name, int k, const std::vector<Phi>& values) {
    RA table(k);
    for (const Phi& value : values) {
        table.addPhi(value);
    }
    const auto path = testOutputPath(name) / "result.ra.txt";
    saveAndCheckRA(table, path);
    std::cout << "  Encoded Phi results: " << path.string() << '\n';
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
    const RA table = Parser().loadRA(testDataPath("compositions/ieice_phis.txt"));
    std::vector<Phi> values;
    for (const auto& entry : table.phis) {
        values.push_back(entry.second);
    }
    require(values.size() == 10U, "IEICE composition fixture must contain ten Phi values");
    return values;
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
    savePhiResults("paper_compositions/middle", 2, middle);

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
        savePhiResults("paper_compositions/right_" + std::to_string(index) + "_2", 2, withPhi2);
        savePhiResults("paper_compositions/right_" + std::to_string(index) + "_3", 2, withPhi3);

        require(withPhi2.size() == 1U && withPhi2[0] == phi[2],
                "Example 3.1 right composition with phi2 is wrong");
        require(withPhi3.empty(),
                "Example 3.1 right composition with phi3 must be empty");
    }
    const bool inverseReturnsToOriginal = inversePhi0.inverse() == phi[0];
    std::cout << "  inverse(inverse(phi0)) == phi0: "
              << (inverseReturnsToOriginal ? "true" : "false") << '\n';
    require(inverseReturnsToOriginal, "inverse must be an involution");

    const RA thesisTable = Parser().loadRA(testDataPath("compositions/thesis_phis.txt"));
    const Phi thesisFirst = thesisTable.getPhi(1);
    const Phi thesisSecond = thesisTable.getPhi(2);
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
    savePhiResults("paper_compositions/thesis", 3, thesisComposition);

    require(thesisComposition.size() == 2U,
            "the thesis Chapter 5 Comp example must have two results");
    require(containsPhi(thesisComposition, thesisExpected1),
            "the thesis Comp example is missing its first result");
    require(containsPhi(thesisComposition, thesisExpected2),
            "the thesis Comp example is missing its second result");
}

void testReplaceDepth() {
    for (const std::string shape : {"chain", "fanin"}) {
        const auto test = loadTestInput("k1_replace_" + shape);
        require(test.rpds.rules.size() == 16 && test.ra.delta.size() == 1,
                test.name + ": expected 16 replace rules and one seed edge");
        for (const auto& rule : test.rpds.rules) {
            require(rule.q2 == (shape == "chain" ? rule.q1 + 1 : 16),
                    test.name + ": unexpected replace target");
        }
        const RA result = runPreTest(test);
        require(result.delta.size() == 17, test.name + ": expected 17 transitions");
        for (int from = 0; from <= 16; ++from) {
            require(containsTransition(result, from, test.ra.getPhi(1), 17),
                    test.name + ": missing transition to the final state");
        }
    }
}

void testPushSelectivity() {
    for (const auto& [name, matchingPaths] : std::map<std::string, int>{
             {"k2_push_all", 32}, {"k2_push_quarter", 8}, {"k2_push_none", 0}}) {
        const auto test = loadTestInput(name);
        // All first edges read x1 and preserve both registers. A path matches
        // exactly when the second edge can read x2 as its stack top.
        int paths = 0, matches = 0;
        for (const auto& first : test.ra.delta) {
            if (first.from != 1) continue;
            for (const auto& second : test.ra.delta) {
                if (second.from != first.to) continue;
                ++paths;
                const Phi& guard = test.ra.getPhi(second.phi);
                if (guard.sameClass(1, guard.topIndex())) ++matches;
            }
        }
        require(test.ra.delta.size() == 36 && paths == 32 && matches == matchingPaths,
                name + ": unexpected number of input edges or matching two-edge paths");
        const RA result = runPreTest(test);
        const bool productive = matches > 0;
        require(result.delta.size() == test.ra.delta.size() + (productive ? 8U : 0U),
                name + ": unexpected total number of transitions");
        for (int to = 6; to <= 13; ++to) {
            require(containsTransition(result, 0, test.rpds.getPhi(1), to) == productive,
                    name + ": unexpected push result");
        }
    }
}

void testPopReplaceCycle() {
    const auto test = loadTestInput("k3_pop_replace_cycle");
    const RA result = runPreTest(test);
    require(result.delta.size() == 4, test.name + ": expected four distinct transitions");
    for (int from : {0, 1}) {
        for (int to : {0, 2}) {
            require(containsTransition(result, from, test.ra.getPhi(1), to),
                    test.name + ": missing transition at the fixed point");
        }
    }
}

void testPreOccurrences() {
    const FileTestInput test = loadTestInput("k3_pop_replace_cycle");
    const RA original = test.ra;
    const RA ordinary = Algorithm{}.preStar(test.rpds, test.ra);
    const RA recorded = Algorithm{}.preStarWithOccurrences(test.rpds, test.ra);
    const int phi = test.ra.delta.front().phi;
    const std::vector<RATransition> expected = {
        {1, phi, 2}, {1, phi, 0}, {0, phi, 2},
        {0, phi, 0}, {1, phi, 2}, {1, phi, 0}
    };
    requireSameTransitionSequence(test.ra, expected, recorded, recorded.delta,
                                  "cyclic generation sequence");
    RA distinct = recorded;
    distinct.delta.clear();
    for (const RATransition& edge : recorded.delta) distinct.addTransition(edge);
    requireSameRA(ordinary, distinct, "recorded cyclic saturation");
    const RA repeated = Algorithm{}.preStarWithOccurrences(test.rpds, test.ra);
    requireSameTransitionSequence(recorded, recorded.delta, repeated, repeated.delta,
                                  "repeated occurrence order");
    requireSameRA(ordinary, Algorithm{}.preStar(test.rpds, test.ra), "run after recording");
    requireSameRA(original, test.ra, "occurrence recording changed its input");

    const FileTestInput rejected = loadTestInput("k2_push_none");
    const RA noCandidates = Algorithm{}.preStarWithOccurrences(rejected.rpds, rejected.ra);
    requireSameRA(rejected.ra, noCandidates, "invalid push paths generated candidates");
    requireSameTransitionSequence(rejected.ra, rejected.ra.delta, noCandidates, noCandidates.delta,
                                  "input sequence without matching rules");
}

void testPrePop() {
    // 卒論 Algorithm 1, pop分岐が (p,phi0)->q を追加することを検証する。
    const FileTestInput test = loadTestInput("pre_pop");
    const RA& input = test.ra;
    const Phi allEqual = input.getPhi(1);

    const RA result = runPreTest(test);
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

    for (const bool pushCase : {false, true}) {
        const FileTestInput test = loadTestInput(pushCase ? "pre_push" : "pre_replace");
        const RA& input = test.ra;

        const RA result = runPreTest(test);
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

    const FileTestInput replaceTest = loadTestInput("post_replace");
    const RA& replaceInput = replaceTest.ra;
    const RA replaceResult = runPostTest(replaceTest);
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

    const FileTestInput popTest = loadTestInput("post_pop");
    const RA& popInput = popTest.ra;
    const RA popResult = runPostTest(popTest);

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
    const FileTestInput test = loadTestInput("post_paper_example");
    const RA& input = test.ra;

    const RA result = runPostTest(test);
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
    const RA config = Parser().loadRA(testDataPath("k3_partition_enumeration/ra.txt"));
    require(config.k == 3, "partition enumeration fixture must request k=3");
    const std::vector<Phi> all = Phi::enumerateAllPhi(config.k);
    savePhiResults("k3_partition_enumeration", config.k, all);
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
    // 卒論第6章6.1「実験1」を卒論形式のファイルから読み込む。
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

    const FileTestInput test = loadTestInput("thesis_experiment1");
    const RPDS& rpds = test.rpds;
    const RA& input = test.ra;
    const Phi phi1 = rpds.getPhi(1);

    bool strictModeRejected = false;
    std::string strictModeMessage;
    try {
        (void)Algorithm().preStar(rpds, input);
    } catch (const std::invalid_argument& error) {
        strictModeMessage = error.what();
        strictModeRejected = std::string(error.what()).find("initial state") != std::string::npos;
    }
#ifdef RPDS_WITH_CUDD
    bool symbolicRejected = false;
    try {
        (void)preStarBDD(rpds, input);
    } catch (const std::invalid_argument& error) {
        symbolicRejected = std::string(error.what()).find("initial state") != std::string::npos;
    }
    require(symbolicRejected, "the BDD must reject Experiment 1 under strict validation");
#endif

    // 卒論自身が正当性保証の対象外と断った上で行っている動作実験を再現する。
    SaturationTrace trace;
    const RA result = runPreTest(test, false, &trace);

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
    const FileTestInput test = loadTestInput("thesis_experiment2");
    const RPDS& rpds = test.rpds;
    const RA& input = test.ra;
    const Phi& phi1 = rpds.getPhi(1);
    const Phi& phi2 = rpds.getPhi(2);
    const Phi& phi3 = input.getPhi(1); // RA内ID 1は論文のphi3。
    const Phi& phi4 = input.getPhi(2); // RA内ID 2は論文のphi4。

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

    RA expectedCandidates = input;
    for (const Phi& phi : paperPhiNew1Occurrences) {
        expectedCandidates.delta.push_back({p1, expectedCandidates.addPhi(phi), q3});
    }
    for (const Phi& phi : paperPhiNew2Occurrences) {
        expectedCandidates.delta.push_back({p2, expectedCandidates.addPhi(phi), q3});
    }
    const RA candidates = reconstructThesisExperiment2Candidates(rpds, input);
    requireSameRA(expectedCandidates, candidates, "thesis candidate metadata and guards");
    requireSameTransitionSequence(expectedCandidates, expectedCandidates.delta,
                                  candidates, candidates.delta, "thesis candidate sequence");
    require(candidates.delta.size() == 19375U
                && countTransitionsBetween(candidates, p1, q3) == 529U
                && countTransitionsBetween(candidates, p2, q3) == 18844U,
            "thesis output must retain every candidate occurrence and both input rows");

    // State and Phi IDs are local identifiers. Reverse the stored input order
    // as well, so reconstruction must find the push and its two-edge path.
    const std::map<int, int> stateIds = {{p1, 73}, {p2, 41}, {q1, 199}, {q2, 17}, {q3, 333}};
    const std::map<int, int> rulePhiIds = {{1, 70}, {2, 3}};
    const std::map<int, int> inputPhiIds = {{1, 70}, {2, 800}};
    RPDS renamedRPDS(rpds.k);
    for (int state : rpds.states) {
        renamedRPDS.addState(stateIds.at(state));
    }
    for (const auto& [id, phi] : rpds.phis) {
        renamedRPDS.addPhi(rulePhiIds.at(id), phi);
    }
    for (auto rule = rpds.rules.rbegin(); rule != rpds.rules.rend(); ++rule) {
        Rule renamed = *rule;
        renamed.q1 = stateIds.at(rule->q1);
        renamed.q2 = stateIds.at(rule->q2);
        renamed.phi = rulePhiIds.at(rule->phi);
        renamedRPDS.addRule(renamed);
    }
    RA renamedInput(input.k);
    for (int state : input.states) renamedInput.addState(stateIds.at(state));
    for (int state : input.initialStates) renamedInput.addInitialState(stateIds.at(state));
    for (int state : input.finalStates) renamedInput.addFinalState(stateIds.at(state));
    for (const auto& [id, phi] : input.phis) renamedInput.addPhi(inputPhiIds.at(id), phi);
    for (auto edge = input.delta.rbegin(); edge != input.delta.rend(); ++edge) {
        renamedInput.addTransition({stateIds.at(edge->from), inputPhiIds.at(edge->phi), stateIds.at(edge->to)});
    }
    renamedInput.addAcceptCondition(stateIds.at(q2), phi3.latter());
    RA renamedExpected = renamedInput;
    for (std::size_t i = input.delta.size(); i < expectedCandidates.delta.size(); ++i) {
        const RATransition& edge = expectedCandidates.delta[i];
        renamedExpected.delta.push_back({
            stateIds.at(edge.from), renamedExpected.addPhi(expectedCandidates.getPhi(edge.phi)), stateIds.at(edge.to)});
    }
    const RA renamedCandidates = reconstructThesisExperiment2Candidates(renamedRPDS, renamedInput);
    requireSameRA(renamedExpected, renamedCandidates, "renamed thesis candidates");
    requireSameTransitionSequence(renamedExpected, renamedExpected.delta,
                                  renamedCandidates, renamedCandidates.delta, "renamed thesis sequence");

    SaturationTrace trace;
    const RA result = runPreTest(test, true, &trace);
    const RA recorded = Algorithm{}.preStarWithOccurrences(rpds, input);
    RA expectedOccurrences = input;
    for (const Phi& phi : phiNew1Occurrences) {
        expectedOccurrences.delta.push_back({p1, expectedOccurrences.addPhi(phi), q3});
    }
    std::set<std::string> visitedFirstGuards;
    for (const Phi& phi : phiNew1Occurrences) {
        if (!visitedFirstGuards.insert(phi.key()).second || !phi.sameClass(1, 10)) {
            continue;
        }
        for (const Phi& candidate : Phi::composePre(phi2, phi)) {
            expectedOccurrences.delta.push_back({p2, expectedOccurrences.addPhi(candidate), q3});
        }
    }
    requireSameRA(expectedOccurrences, recorded, "Experiment 2 recorded candidate metadata");
    requireSameTransitionSequence(expectedOccurrences, expectedOccurrences.delta, recorded, recorded.delta,
                                  "Experiment 2 actual candidate sequence");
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

void testK5GuardVariants() {
    // A final value can equal at most one original value. For f changed
    // registers the distinct output guards correspond to partial matchings.
    const std::vector<std::size_t> expectedGuards = {1, 2, 7, 34};
    for (std::size_t f = 0; f < expectedGuards.size(); ++f) {
        const auto test = loadTestInput("k5_guard_free" + std::to_string(f));
        const RA result = runPreTest(test);
        const auto count = expectedGuards[f];
        require(result.delta.size() == 2 + 2 * count,
                test.name + ": unexpected total number of transitions");
        for (int from : {0, 1}) {
            require(countTransitionsBetween(result, from, 4) == count,
                    test.name + ": unexpected number of output guards");
            // Both extremes are feasible: all changes persist, or all values return.
            for (int guardId : {1, 2}) {
                require(containsTransition(result, from, test.rpds.getPhi(guardId), 4),
                        test.name + ": missing an expected output guard");
            }
        }
    }
}

void testNewK3MultiRoundReplaceCase() {
    // 新規ケース: 規則を依存関係と逆順に置き、pre*が1周で打ち切らず
    // 新規遷移がなくなるまで反復することを検証する。
    constexpr int stateA = 20;
    constexpr int stateB = 21;
    constexpr int stateC = 22;
    constexpr int finalState = 23;

    // 全レジスタを保存し、x1だけがtopと等しい。x2とx3は互いにもtopにも異なる。
    const FileTestInput test = loadTestInput("k3_multi_round_replace");
    const RA& input = test.ra;
    const Phi stableX1Top = input.getPhi(1);

    const std::vector<Phi> selfComposition =
        Phi::composePre(stableX1Top, stableX1Top);
    std::cout << "\n[New k=3 fixture: Phi self-composition]\n"
              << "  Stable Phi: ";
    stableX1Top.print(std::cout);
    std::cout << '\n';
    printPhiResults("Comp(stable Phi, stable Phi)", selfComposition);
    require(selfComposition.size() == 1U && selfComposition[0] == stableX1Top,
            "the new k=3 fixture must be stable under pre composition");

    const RA result = runPreTest(test);

    const std::map<int, std::string> stateNames = {
        {stateA, "A"}, {stateB, "B"}, {stateC, "C"}, {finalState, "final"}
    };
    (void)showTransitionDifference(
        "New k=3 multi-round replace case",
        input,
        result,
        stateNames);
    // 規則の依存関係の説明。現在の差分worklistでは空になれば終了する。
    std::cout << "  Saturation dependency:\n"
              << "    Round 1: C -> final lets rule B -> C add B -> final.\n"
              << "    Round 2: new B -> final lets rule A -> B add A -> final.\n"
              << "    The worklist is empty, so saturation stops.\n";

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

    const FileTestInput test = loadTestInput("k3_chain_before_fix");
    const RPDS& rpds = test.rpds;
    const RA& input = test.ra;
    const Phi originalPhi1 = rpds.getPhi(1);
    const Phi originalPhi3 = rpds.getPhi(3);

    require(!originalPhi1.sameClass(0, originalPhi1.topIndex()),
            "the before-fix phi1 must keep x1 different from y");
    require(!originalPhi3.sameClass(1, originalPhi3.topIndex()),
            "the before-fix phi3 must keep x2 different from y");

    const RA result = runPreTest(test);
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
    const FileTestInput partialTest = loadTestInput("k3_chain_partial_fix");
    const RA& partiallyFixedInput = partialTest.ra;

    const RA partiallyFixedResult =
        runPreTest(partialTest);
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

    const FileTestInput test = loadTestInput("k3_chain_after_fix");
    const RPDS& rpds = test.rpds;
    const RA& input = test.ra;
    const Phi phi1 = rpds.getPhi(1);
    const Phi phi3 = rpds.getPhi(3);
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

    const RA result = runPreTest(test);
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

        const FileTestInput test = loadTestInput("delta_pre_late_first");
        const RA& input = test.ra;

        SaturationTrace trace;
        const RA result = runPreTest(test, true, &trace);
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

        const FileTestInput test = loadTestInput("delta_pre_late_second");
        const RA& input = test.ra;

        SaturationTrace trace;
        const RA result = runPreTest(test, false, &trace);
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

        const FileTestInput test = loadTestInput("delta_post_late_second");
        const RA& input = test.ra;

        SaturationTrace trace;
        const RA result = runPostTest(test, &trace);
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

        const FileTestInput test = loadTestInput("delta_post_late_first");
        const RA& input = test.ra;

        SaturationTrace trace;
        const RA result = runPostTest(test, &trace);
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

void testThesisEncodingIO() {
    // 卒論の最小例を独立した整数列で確認し、読み込み→保存→読み込みでも
    // 状態・規則・同値関係を失わないことを検証する。
    const Parser parser;
    const FileTestInput test = loadTestInput("pre_pop");
    const auto directory = testOutputPath("thesis_encoding_io");
    require(test.rpds.getPhi(1) == Phi::fromClasses(1, {{0, 1, 2}}),
            "the encoded cycle 2 3 1 must mean all three symbols are equal");
    require(test.rpds.rules.at(0).gamma.empty(),
            "the encoded registers 0 0 must mean pop");

    const auto rpdsPath = directory / "rpds.txt";
    const auto raPath = directory / "ra.txt";
    parser.saveRPDS(test.rpds, rpdsPath);
    saveAndCheckRA(test.ra, raPath);
    auto readText = [](const std::filesystem::path& path) {
        std::ifstream stream(path);
        require(static_cast<bool>(stream), "cannot read encoded output for verification");
        return std::string(std::istreambuf_iterator<char>(stream),
                           std::istreambuf_iterator<char>());
    };
    require(readText(rpdsPath) ==
                "number of registers:\n1\n\nP:\n0 1\n\nDelta:\n0 1 1 0 0\n\nPhi:\n1 2 3 1\n",
            "RPDS writer does not match the thesis encoding");
    require(readText(raPath) ==
                "number of registers:\n1\n\nQ:\n0 1 2\n\nP:\n0 1\n\nF:\n2\n\nDelta:\n1 1 2\n\nPhi:\n1 2 3 1\n",
            "RA writer must use P and the thesis Phi encoding without unused extensions");

    // 旧形式のI:やindex base指定も引き続き読み込めることを確認する。
    const RA legacyRA = parser.loadRA(testDataPath("../sample_post_ra.txt"));
    require(legacyRA.initialStates == std::set<int>({0, 1, 2}),
            "legacy I header is no longer accepted");
    saveAndCheckRA(legacyRA, directory / "legacy_converted.ra.txt");
    const RPDS legacyRPDS = parser.loadRPDS(testDataPath("../sample.txt"));
    parser.saveRPDS(legacyRPDS, directory / "legacy_converted.rpds.txt");
    const RPDS restored = parser.loadRPDS(directory / "legacy_converted.rpds.txt");
    require(legacyRPDS.k == restored.k && legacyRPDS.states == restored.states
                && legacyRPDS.rules.size() == restored.rules.size(),
            "RPDS round trip changed its register count, states or rule count");
    for (std::size_t i = 0; i < restored.rules.size(); ++i) {
        const Rule& before = legacyRPDS.rules[i];
        const Rule& after = restored.rules[i];
        require(before.q1 == after.q1 && before.q2 == after.q2
                    && before.gamma == after.gamma
                    && legacyRPDS.getPhi(before.phi) == restored.getPhi(after.phi),
                "renumbering the encoded Phi IDs changed an RPDS rule");
    }
    int phiId = 1;
    for (const auto& entry : restored.phis) {
        require(entry.first == phiId++, "saved Phi IDs must be consecutive from one");
    }

    bool missingRejected = false;
    try {
        (void)parser.loadRPDS(testDataPath("missing-case/rpds.txt"));
    } catch (const std::runtime_error&) {
        missingRejected = true;
    }
    require(missingRejected, "missing input must fail instead of using built-in values");
    std::cout << "\n[Thesis encoding verified: cycles, P, Phi numbering, legacy input, round trips]\n";
}

struct TestCase {
    const char* name;
    void (*run)();
};

#ifdef RPDS_WITH_CUDD
std::set<std::string> guardKeys(const std::vector<Phi>& guards) {
    std::set<std::string> keys;
    for (const Phi& guard : guards) {
        keys.insert(guard.key());
    }
    return keys;
}

void testBDDCompositions() {
    const std::size_t bellCounts[] = {1, 5, 52}; // B_1, B_3, B_5
    for (int k = 0; k <= 2; ++k) {
        const auto guards = Phi::enumerateAllPhi(k);
        require(guardKeys(guards).size() == bellCounts[k] && guards.size() == bellCounts[k],
                "incomplete guard enumeration for k=" + std::to_string(k));
        for (const Phi& first : guards) {
            for (const Phi& second : guards) {
                const auto expected = guardKeys(Phi::composePre(first, second));
                const auto symbolic = composePreBDD(first, second);
                require(symbolic.size() == expected.size() && guardKeys(symbolic) == expected,
                        "BDD composition differs for " + first.key() + " and " + second.key());
            }
        }
        std::cout << "k=" << k << ": compared " << guards.size() * guards.size()
                  << " ordered guard pairs\n";
    }
}

void testBDDSaturation() {
    const Phi equal = Phi::fromClasses(1, {{0, 1, 2}});
    const RA mixed = runPreTest(loadTestInput("pre_mixed"));
    require(mixed.delta.size() == 4 && containsTransition(mixed, 3, equal, 4)
                && containsTransition(mixed, 1, equal, 2) && containsTransition(mixed, 2, equal, 4)
                && containsTransition(mixed, 0, equal, 4),
            "push must join the pop and replace results in the mixed example");

    const RA sameRound = runPreTest(loadTestInput("pre_two_new"));
    require(sameRound.delta.size() == 3 && containsTransition(sameRound, 1, equal, 2)
                && containsTransition(sameRound, 2, equal, 3)
                && containsTransition(sameRound, 0, equal, 3),
            "push must join two pop transitions from the same round");

    // The two second edges have the same endpoints but different guards C.
    // Rebinding C after the first composition also admits {{0,1,4},{2},{3}}.
    const RA correlated = runPreTest(loadTestInput("pre_push_two_guards"));
    require(correlated.delta.size() == 5
                && containsTransition(correlated, 10, Phi::fromClasses(2, {{0, 1, 4}, {2, 3}}), 99)
                && containsTransition(correlated, 10, Phi::fromClasses(2, {{0, 1, 3, 4}, {2}}), 99),
            "both halves of a push must test the same second-edge guard");

    const RA noRegisters = runPreTest(loadTestInput("pre_zero_registers"));
    require(noRegisters.delta.size() == 1
                && containsTransition(noRegisters, 42, Phi::fromClasses(0, {{0}}), 42),
            "k=0 and a single state must restore the unique guard and state ID");
}

void testPreOutput() {
    const Parser parser;
    for (const std::string name :
         {"k3_pop_replace_cycle", "pre_push_two_guards", "thesis_experiment1", "thesis_experiment2"}) {
        const FileTestInput test = loadTestInput(name);
        const bool strict = name != "thesis_experiment1";
        const RA explicitResult = Algorithm{}.preStar(test.rpds, test.ra, strict);
        const RA bddResult = preStarBDD(test.rpds, test.ra, strict);
        const auto directory = testOutputPath("pre_output") / name / "nested" / "results";
        const bool thesisCandidates = name == "thesis_experiment2";
        const auto count = savePreStarResults(
            test.rpds, test.ra, explicitResult, bddResult, strict, directory, thesisCandidates);
        require(count == (thesisCandidates ? 19375U : 0U), "saved candidate row count is incorrect");
        for (const std::string filename : {"explicit.ra.txt", "bdd.ra.txt"}) {
            const auto path = directory / filename;
            require(std::filesystem::is_regular_file(path), "expected a saved RA file");
            const RA restored = parser.loadRA(path);
            requireSameRA(explicitResult, restored, "saved " + name + "/" + filename);
            const auto rows = readEncodedTransitionRows(path);
            require(rows.size() == explicitResult.delta.size(),
                    "saved final RA contains repeated transitions");
        }
        const auto repeatedPath = directory / "explicit-with-duplicates.ra.txt";
        require(std::filesystem::is_regular_file(repeatedPath), "expected a repeated-candidate RA file");
        const RA repeatedRestored = parser.loadRA(repeatedPath);
        requireSameRA(explicitResult, repeatedRestored, "recorded candidates semantic round trip");
        const RA recorded = Algorithm{}.preStarWithOccurrences(test.rpds, test.ra, strict);
        requireSameTransitionSequence(recorded, recorded.delta, repeatedRestored,
                                      readEncodedTransitionRows(repeatedPath), "serialized actual candidates");
        if (thesisCandidates) {
            const auto path = directory / "explicit-thesis-candidates.ra.txt";
            const RA restored = parser.loadRA(path);
            requireSameRA(explicitResult, restored, "thesis candidate semantic round trip");
            const RA expected = reconstructThesisExperiment2Candidates(test.rpds, test.ra);
            requireSameTransitionSequence(expected, expected.delta, restored, readEncodedTransitionRows(path),
                                          "serialized thesis candidate rows");
        } else {
            bool rejected = false;
            try {
                (void)reconstructThesisExperiment2Candidates(test.rpds, test.ra);
            } catch (const std::invalid_argument&) {
                rejected = true;
            }
            require(rejected, "thesis reconstruction must reject an unrelated input");
        }
        requireSameRA(explicitResult, Algorithm{}.preStar(test.rpds, test.ra, strict),
                      "explicit result after output");
        requireSameRA(bddResult, preStarBDD(test.rpds, test.ra, strict), "BDD result after output");
    }
}
#endif

const std::vector<TestCase>& allTestCases() {
    static const std::vector<TestCase> cases = {
        {"paper_compositions", &testPaperCompositions},
        {"pre_occurrences", &testPreOccurrences},
#ifdef RPDS_WITH_CUDD
        {"bdd_compositions", &testBDDCompositions},
        {"bdd_saturation", &testBDDSaturation},
        {"pre_output", &testPreOutput},
#endif
        {"replace_depth", &testReplaceDepth},
        {"push_selectivity", &testPushSelectivity},
        {"pop_replace_cycle", &testPopReplaceCycle},
        {"pre_pop", &testPrePop},
        {"pre_replace_push", &testPreReplaceAndPush},
        {"post_replace_pop", &testPostReplaceAndPopAcceptance},
        {"post_paper_example", &testPostPaperExample},
        {"k3_partition_enumeration", &testK3PartitionEnumerationRegression},
        {"thesis_experiment1", &testThesisK3Experiment1},
        {"thesis_experiment2", &testThesisK5Experiment2},
        {"k5_guard_variants", &testK5GuardVariants},
        {"k3_multi_round_replace", &testNewK3MultiRoundReplaceCase},
        {"k3_chain_before_fix", &testProposedK3ChainBeforeFix},
        {"k3_chain_after_fix", &testProposedK3ChainAfterFix},
        {"differential_saturation", &testDifferentialSaturationWorklists},
        {"thesis_encoding_io", &testThesisEncodingIO}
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
