#include "parser.h"

#include <algorithm>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

// 行頭・行末の空白を除く。入力の空行やインデントの違いを許容するために使う。
std::string trim(std::string value) {
    const auto first = std::find_if_not(value.begin(), value.end(), [](unsigned char ch) {
        return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
    });
    const auto last = std::find_if_not(value.rbegin(), value.rend(), [](unsigned char ch) {
        return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
    }).base();
    if (first >= last) {
        return {};
    }
    return std::string(first, last);
}

// UTF-8 BOMと#以降のコメントを除き、意味のある行だけを返す。
std::vector<std::string> readLines(const std::filesystem::path& filename) {
    std::ifstream input(filename);
    if (!input) {
        throw std::runtime_error("cannot open input file: " + filename.string());
    }

    std::vector<std::string> answer;
    std::string line;
    while (std::getline(input, line)) {
        if (line.size() >= 3U
            && static_cast<unsigned char>(line[0]) == 0xEFU
            && static_cast<unsigned char>(line[1]) == 0xBBU
            && static_cast<unsigned char>(line[2]) == 0xBFU) {
            line.erase(0, 3);
        }
        const std::size_t comment = line.find('#');
        if (comment != std::string::npos) {
            line.erase(comment);
        }
        line = trim(line);
        if (!line.empty()) {
            answer.push_back(std::move(line));
        }
    }
    return answer;
}

// 1行を空白区切りの整数列へ変換する。
// 数字以外が残った場合は、黙って無視せず入力エラーにする。
std::vector<int> parseIntegers(const std::string& line) {
    std::istringstream input(line);
    std::vector<int> answer;
    int value = 0;
    while (input >> value) {
        answer.push_back(value);
    }
    if (!input.eof()) {
        throw std::invalid_argument("expected an integer list, got: " + line);
    }
    return answer;
}

// 「number of registers:」など、次行に整数を1つ取るヘッダ用。
int parseScalar(const std::vector<std::string>& lines, std::size_t& index, const char* name) {
    if (++index >= lines.size()) {
        throw std::invalid_argument(std::string("missing value after ") + name);
    }
    const std::vector<int> values = parseIntegers(lines[index]);
    if (values.size() != 1U) {
        throw std::invalid_argument(std::string(name) + " expects exactly one integer");
    }
    return values[0];
}

// ファイル上の0/1始まりを、内部の0始まりsuccessor配列へ統一する。
// base未指定時は0を含めば0始まり、それ以外は論文どおり1始まりと判定する。
std::vector<int> normalizeSuccessors(std::vector<int> values, int size, int requestedBase) {
    if (static_cast<int>(values.size()) != size) {
        throw std::invalid_argument("equivalence relation has the wrong number of successors");
    }

    int base = requestedBase;
    if (base == -1) {
        if (std::find(values.begin(), values.end(), 0) != values.end()) {
            base = 0;
        } else {
            // 0を含まない曖昧な列は、卒論の入力形式に合わせて1始まりとする。
            // "phi index base:" を書けば明示的に上書きできる。
            base = 1;
        }
    }
    if (base != 0 && base != 1) {
        throw std::invalid_argument("phi index base must be zero or one");
    }
    for (int& value : values) {
        value -= base;
    }
    return values;
}

// 規則のj1/j2を内部の0始まりへ変換する。
// 1始まり形式では0が「レジスタをpushしない」ことを表す。
int normalizeRegister(int value, int base) {
    if (base == 1) {
        return value == 0 ? -1 : value - 1;
    }
    if (base == 0) {
        return value;
    }
    throw std::invalid_argument("register index base must be zero or one");
}

template <typename Range>
void writeValues(std::ostream& output, const Range& values) {
    bool first = true;
    for (const auto& value : values) {
        if (!first) {
            output << ' ';
        }
        first = false;
        output << value;
    }
    output << '\n';
}

enum class Section {
    None,
    States,
    Initial,
    Final,
    Delta,
    Accept,
    Phi
};

} // namespace

RPDS Parser::loadRPDS(const std::filesystem::path& filename) const {
    const std::vector<std::string> lines = readLines(filename);
    int registerCount = -1;
    int registerBase = 1;
    int phiBase = -1;
    Section section = Section::None;
    std::vector<int> states;
    std::vector<std::vector<int>> rawRules;
    std::vector<std::vector<int>> rawPhis;

    // まず各セクションを生の整数列として収集する。
    // PhiがDeltaより後に書かれていてもよいよう、ここではまだ参照解決しない。
    for (std::size_t index = 0; index < lines.size(); ++index) {
        const std::string& line = lines[index];
        if (line == "number of registers:") {
            registerCount = parseScalar(lines, index, "number of registers:");
            section = Section::None;
        } else if (line == "register index base:") {
            registerBase = parseScalar(lines, index, "register index base:");
            section = Section::None;
        } else if (line == "phi index base:") {
            phiBase = parseScalar(lines, index, "phi index base:");
            section = Section::None;
        } else if (line == "P:") {
            section = Section::States;
        } else if (line == "Delta:") {
            section = Section::Delta;
        } else if (line == "Phi:") {
            section = Section::Phi;
        } else if (section == Section::States) {
            const std::vector<int> values = parseIntegers(line);
            states.insert(states.end(), values.begin(), values.end());
        } else if (section == Section::Delta) {
            rawRules.push_back(parseIntegers(line));
        } else if (section == Section::Phi) {
            rawPhis.push_back(parseIntegers(line));
        } else {
            throw std::invalid_argument("unrecognized RPDS input line: " + line);
        }
    }

    if (registerCount < 0) {
        throw std::invalid_argument("RPDS input is missing number of registers");
    }
    RPDS rpds(registerCount);
    for (const int state : states) {
        rpds.addState(state);
    }

    // 規則が参照できるよう、Phiを先に構築する。
    for (const std::vector<int>& raw : rawPhis) {
        if (raw.size() != static_cast<std::size_t>(2 * registerCount + 2)) {
            throw std::invalid_argument("RPDS Phi line must contain an id and 2k+1 successors");
        }
        const int identifier = raw[0];
        std::vector<int> successors(raw.begin() + 1, raw.end());
        successors = normalizeSuccessors(std::move(successors), 2 * registerCount + 1, phiBase);
        rpds.addPhi(identifier, Phi::fromSuccessors(registerCount, successors, identifier));
    }

    // DeltaをRuleへ変換する。j1/j2の有無からpop/replace/pushが決まる。
    for (std::size_t ruleIndex = 0; ruleIndex < rawRules.size(); ++ruleIndex) {
        const std::vector<int>& raw = rawRules[ruleIndex];
        Rule rule;
        rule.id = static_cast<int>(ruleIndex);
        int firstRegister = -1;
        int secondRegister = -1;

        if (raw.size() == 5U) {
            // 卒論形式: source phi target j1 j2
            rule.q1 = raw[0];
            rule.phi = raw[1];
            rule.q2 = raw[2];
            firstRegister = normalizeRegister(raw[3], registerBase);
            secondRegister = normalizeRegister(raw[4], registerBase);
        } else if (raw.size() == 6U) {
            // 修正前プロトタイプとの互換用。
            // 2列目に現在のRPDS定義では使わない有限スタック記号が入っていた。
            rule.q1 = raw[0];
            rule.phi = raw[2];
            rule.q2 = raw[3];
            firstRegister = normalizeRegister(raw[4], registerBase);
            secondRegister = normalizeRegister(raw[5], registerBase);
        } else {
            throw std::invalid_argument("RPDS Delta line must contain five integers");
        }

        if (firstRegister < 0 && secondRegister >= 0) {
            throw std::invalid_argument("an RPDS rule cannot have j2 without j1");
        }
        if (firstRegister >= 0) {
            rule.gamma.push_back(firstRegister);
        }
        if (secondRegister >= 0) {
            rule.gamma.push_back(secondRegister);
        }
        rpds.addRule(rule);
    }

    rpds.validate();
    return rpds;
}

RA Parser::loadRA(const std::filesystem::path& filename) const {
    const std::vector<std::string> lines = readLines(filename);
    int registerCount = -1;
    int phiBase = -1;
    Section section = Section::None;
    std::vector<int> states;
    std::vector<int> initial;
    std::vector<int> finalStates;
    std::vector<std::vector<int>> rawTransitions;
    std::vector<std::vector<int>> rawAccept;
    std::vector<std::vector<int>> rawPhis;

    // RPDSと同様に、まずセクションごとの生データを集める。
    for (std::size_t index = 0; index < lines.size(); ++index) {
        const std::string& line = lines[index];
        if (line == "number of registers:") {
            registerCount = parseScalar(lines, index, "number of registers:");
            section = Section::None;
        } else if (line == "phi index base:") {
            phiBase = parseScalar(lines, index, "phi index base:");
            section = Section::None;
        } else if (line == "Q:") {
            section = Section::States;
        } else if (line == "P:" || line == "I:") {
            // 卒論のRAは初期状態集合をPと書く。旧ファイルのIも読み込み可能。
            section = Section::Initial;
        } else if (line == "F:") {
            section = Section::Final;
        } else if (line == "Delta:") {
            section = Section::Delta;
        } else if (line == "Accept:") {
            section = Section::Accept;
        } else if (line == "Phi:") {
            section = Section::Phi;
        } else if (section == Section::States) {
            const auto values = parseIntegers(line);
            states.insert(states.end(), values.begin(), values.end());
        } else if (section == Section::Initial) {
            const auto values = parseIntegers(line);
            initial.insert(initial.end(), values.begin(), values.end());
        } else if (section == Section::Final) {
            const auto values = parseIntegers(line);
            finalStates.insert(finalStates.end(), values.begin(), values.end());
        } else if (section == Section::Delta) {
            rawTransitions.push_back(parseIntegers(line));
        } else if (section == Section::Accept) {
            rawAccept.push_back(parseIntegers(line));
        } else if (section == Section::Phi) {
            rawPhis.push_back(parseIntegers(line));
        } else {
            throw std::invalid_argument("unrecognized RA input line: " + line);
        }
    }

    if (registerCount < 0) {
        throw std::invalid_argument("RA input is missing number of registers");
    }
    RA automaton(registerCount);
    for (const int state : states) {
        automaton.addState(state);
    }
    for (const int state : initial) {
        automaton.addInitialState(state);
    }
    for (const int state : finalStates) {
        automaton.addFinalState(state);
    }

    for (const std::vector<int>& raw : rawPhis) {
        if (raw.size() != static_cast<std::size_t>(2 * registerCount + 2)) {
            throw std::invalid_argument("RA Phi line must contain an id and 2k+1 successors");
        }
        const int identifier = raw[0];
        std::vector<int> successors(raw.begin() + 1, raw.end());
        successors = normalizeSuccessors(std::move(successors), 2 * registerCount + 1, phiBase);
        automaton.addPhi(identifier, Phi::fromSuccessors(registerCount, successors, identifier));
    }

    // Phiを全登録した後で、遷移が参照するPhi IDを解決する。
    for (const std::vector<int>& raw : rawTransitions) {
        if (raw.size() != 3U) {
            throw std::invalid_argument("RA Delta line must contain: source phi target");
        }
        (void)automaton.addTransition({raw[0], raw[1], raw[2]});
    }

    // AcceptはIEICE論文の (state, レジスタ等値関係) を表す。
    // Phiと異なり、successor数はtopやx'を含まないk個だけ。
    for (const std::vector<int>& raw : rawAccept) {
        if (raw.size() != static_cast<std::size_t>(registerCount + 1)) {
            throw std::invalid_argument("RA Accept line must contain a state and k successors");
        }
        const int state = raw[0];
        std::vector<int> successors(raw.begin() + 1, raw.end());
        successors = normalizeSuccessors(std::move(successors), registerCount, phiBase);
        (void)automaton.addAcceptCondition(
            state,
            RegisterRelation::fromSuccessors(registerCount, successors));
    }

    // ここでは一般の整形式RAとして検証する。
    // 「初期/RPDS状態へ入る遷移がない」という論文固有の入力条件は、
    // 飽和アルゴリズムを呼ぶ時点で改めて検査する。
    automaton.validate(false);
    return automaton;
}

void Parser::saveRPDS(const RPDS& rpds, const std::filesystem::path& filename) const {
    rpds.validate();
    std::ofstream output(filename);
    if (!output) {
        throw std::runtime_error("cannot open RPDS output file: " + filename.string());
    }
    output << "number of registers:\n" << rpds.k << "\n\n";
    output << "P:\n";
    writeValues(output, rpds.states);
    output << "\nDelta:\n";
    // 卒論4.2節に合わせ、出力ファイル内のPhi IDを1..|Phi|に採番する。
    // 内部IDや入力ファイルのIDは変えず、遷移の参照と一緒に変換する。
    std::map<int, int> phiIds;
    int nextPhiId = 1;
    for (const auto& entry : rpds.phis) {
        phiIds.emplace(entry.first, nextPhiId++);
    }
    for (const Rule& rule : rpds.rules) {
        const int first = rule.gamma.empty() ? 0 : rule.gamma[0] + 1;
        const int second = rule.gamma.size() < 2U ? 0 : rule.gamma[1] + 1;
        output << rule.q1 << ' ' << phiIds.at(rule.phi) << ' ' << rule.q2 << ' '
               << first << ' ' << second << '\n';
    }
    output << "\nPhi:\n";
    for (const auto& entry : rpds.phis) {
        output << phiIds.at(entry.first);
        for (const int successor : entry.second.successors(1)) {
            output << ' ' << successor;
        }
        output << '\n';
    }
    output.flush();
    if (!output) {
        throw std::runtime_error("failed to write RPDS output file: " + filename.string());
    }
}

void Parser::saveRA(const RA& automaton, const std::filesystem::path& filename) const {
    // pre*はRPDS/初期状態を遷移先にすることがある。
    // 「初期状態への遷移なし」は入力時の前提なので、出力保存時には要求しない。
    automaton.validate(false);
    std::ofstream output(filename);
    if (!output) {
        throw std::runtime_error("cannot open RA output file: " + filename.string());
    }
    output << "number of registers:\n" << automaton.k << "\n\nQ:\n";
    writeValues(output, automaton.states);
    output << "\nP:\n";
    writeValues(output, automaton.initialStates);
    output << "\nF:\n";
    writeValues(output, automaton.finalStates);
    output << "\nDelta:\n";
    std::map<int, int> phiIds;
    int nextPhiId = 1;
    for (const auto& entry : automaton.phis) {
        phiIds.emplace(entry.first, nextPhiId++);
    }
    for (const RATransition& transition : automaton.delta) {
        output << transition.from << ' ' << phiIds.at(transition.phi) << ' ' << transition.to << '\n';
    }
    // 卒論pre*のFだけではpost*の条件付き受理を表せないため、必要な場合のみ
    // Accept拡張を出す。受理条件がないpre*出力にはこの節を出さない。
    if (!automaton.acceptingConditions.empty()) {
        output << "\nAccept:\n";
    }
    for (const AcceptCondition& condition : automaton.acceptingConditions) {
        output << condition.state;
        for (const int successor : condition.relation.successors(1)) {
            output << ' ' << successor;
        }
        output << '\n';
    }
    output << "\nPhi:\n";
    for (const auto& entry : automaton.phis) {
        output << phiIds.at(entry.first);
        for (const int successor : entry.second.successors(1)) {
            output << ' ' << successor;
        }
        output << '\n';
    }
    output.flush();
    if (!output) {
        throw std::runtime_error("failed to write RA output file: " + filename.string());
    }
}
