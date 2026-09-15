#include "Phi.h"

#include "UnionFind.h"

#include <algorithm>
#include <functional>
#include <map>
#include <numeric>
#include <ostream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

namespace {

// 外部入力や合成式で使う添字を一か所で検査し、
// 不正なPhiを作った時点で分かりやすい例外にする。
void checkIndex(int value, int size, const char* what) {
    if (value < 0 || value >= size) {
        throw std::out_of_range(std::string(what) + " index is out of range");
    }
}

// 同じ分割でもクラス番号の付け方は複数ある。
// 例: [5,5,8] と [0,0,1] をどちらも [0,0,1] に正規化し、
// Phiの比較やキャッシュキーを表現方法に依存させない。
std::vector<int> canonicalLabels(const std::vector<int>& labels) {
    std::map<int, int> normalized;
    std::vector<int> answer(labels.size());
    int next = 0;
    for (std::size_t index = 0; index < labels.size(); ++index) {
        const int label = labels[index];
        const auto found = normalized.find(label);
        if (found == normalized.end()) {
            normalized.emplace(label, next);
            answer[index] = next;
            ++next;
        } else {
            answer[index] = found->second;
        }
    }
    return answer;
}

// {{0,2},{1}} のような同値類の集合から、各記号が属するクラス番号を作る。
// 全記号がちょうど1回ずつ現れることもここで検査する。
std::vector<int> labelsFromClasses(
    int size,
    const std::vector<std::vector<int>>& classes,
    const char* what) {

    if (size < 0) {
        throw std::invalid_argument(std::string(what) + " size cannot be negative");
    }

    std::vector<int> labels(static_cast<std::size_t>(size), -1);
    for (std::size_t classIndex = 0; classIndex < classes.size(); ++classIndex) {
        if (classes[classIndex].empty()) {
            throw std::invalid_argument(std::string(what) + " cannot contain an empty class");
        }
        for (const int symbol : classes[classIndex]) {
            checkIndex(symbol, size, what);
            if (labels[static_cast<std::size_t>(symbol)] != -1) {
                throw std::invalid_argument(std::string(what) + " contains a symbol more than once");
            }
            labels[static_cast<std::size_t>(symbol)] = static_cast<int>(classIndex);
        }
    }

    if (std::find(labels.begin(), labels.end(), -1) != labels.end()) {
        throw std::invalid_argument(std::string(what) + " does not cover every symbol");
    }
    return canonicalLabels(labels);
}

// 論文・入力ファイルで使われる巡回置換 f(1),...,f(n) を同値類へ変換する。
// 同じ同値類の要素は1つのcycleとして表されるため、successorsは置換になる。
std::vector<int> labelsFromSuccessors(
    int size,
    const std::vector<int>& successors,
    const char* what) {

    if (static_cast<int>(successors.size()) != size) {
        throw std::invalid_argument(std::string(what) + " successor list has the wrong length");
    }

    std::vector<int> indegree(static_cast<std::size_t>(size), 0);
    for (const int successor : successors) {
        checkIndex(successor, size, what);
        ++indegree[static_cast<std::size_t>(successor)];
    }
    if (std::find_if(indegree.begin(), indegree.end(), [](int degree) { return degree != 1; }) != indegree.end()) {
        throw std::invalid_argument(std::string(what) + " successor list must be a permutation of cycles");
    }

    std::vector<int> labels(static_cast<std::size_t>(size), -1);
    int classIndex = 0;
    for (int start = 0; start < size; ++start) {
        if (labels[static_cast<std::size_t>(start)] != -1) {
            continue;
        }
        int current = start;
        do {
            if (labels[static_cast<std::size_t>(current)] != -1) {
                throw std::invalid_argument(std::string(what) + " contains a malformed cycle");
            }
            labels[static_cast<std::size_t>(current)] = classIndex;
            current = successors[static_cast<std::size_t>(current)];
        } while (current != start);
        ++classIndex;
    }
    return canonicalLabels(labels);
}

// 内部のクラス表現を、入力ファイルと同じsuccessor-cycle形式へ戻す。
std::vector<int> successorsFromLabels(const std::vector<int>& labels, int indexBase) {
    if (indexBase != 0 && indexBase != 1) {
        throw std::invalid_argument("index base must be zero or one");
    }

    std::map<int, std::vector<int>> groups;
    for (std::size_t symbol = 0; symbol < labels.size(); ++symbol) {
        groups[labels[symbol]].push_back(static_cast<int>(symbol));
    }

    std::vector<int> successors(labels.size(), -1);
    for (const auto& entry : groups) {
        const std::vector<int>& group = entry.second;
        for (std::size_t index = 0; index < group.size(); ++index) {
            const int from = group[index];
            const int to = group[(index + 1U) % group.size()];
            successors[static_cast<std::size_t>(from)] = to + indexBase;
        }
    }
    return successors;
}

// Phiの意味が同じなら必ず同じ文字列になる正規化キー。
std::string keyFromLabels(int size, const std::vector<int>& labels) {
    const std::vector<int> normalized = canonicalLabels(labels);
    std::ostringstream output;
    output << size << ':';
    for (std::size_t index = 0; index < normalized.size(); ++index) {
        if (index != 0U) {
            output << ',';
        }
        output << normalized[index];
    }
    return output.str();
}

// 合成の定義から得られる「この2記号は同じ／異なる」という制約を蓄積する。
// transitiveConstraintは、論文の (a AND b) / (a XOR b) 条件をそのまま表す。
struct ConstraintBuilder {
    explicit ConstraintBuilder(int sizeValue) : size(sizeValue) {}

    int size;
    std::vector<std::pair<int, int>> equalPairs;
    std::vector<std::pair<int, int>> differentPairs;

    void equal(int left, int right) {
        equalPairs.emplace_back(left, right);
    }

    void different(int left, int right) {
        differentPairs.emplace_back(left, right);
    }

    void exact(int left, int right, bool areEqual) {
        if (areEqual) {
            equal(left, right);
        } else {
            different(left, right);
        }
    }

    void transitiveConstraint(int left, int right, bool first, bool second) {
        if (first && second) {
            equal(left, right);
        } else if (first != second) {
            different(left, right);
        }
    }
};

// 制約を満たすすべての等価関係を構成する中心処理。
//
// 1. equalPairsをUnion-Findで必須同値類へまとめる。
// 2. differentPairsに矛盾がないか調べる。
// 3. 必須同値類を、非同値制約を破らない全パターンで再分割する。
//
// 最初からBell数個の全Phiを検査するより、制約の強い合成で大幅に候補を減らせる。
std::vector<Phi> solveConstraints(
    int registerCount,
    const std::vector<std::pair<int, int>>& equalPairs,
    const std::vector<std::pair<int, int>>& differentPairs) {

    if (registerCount < 0) {
        throw std::invalid_argument("register count cannot be negative");
    }
    const int symbolCount = 2 * registerCount + 1;
    UnionFind components(symbolCount);

    // 必ず等しい記号を同じ連結成分へまとめる。
    for (const auto& pair : equalPairs) {
        checkIndex(pair.first, symbolCount, "Phi constraint");
        checkIndex(pair.second, symbolCount, "Phi constraint");
        components.unite(pair.first, pair.second);
    }
    // 「異なるべき2記号」が同じ成分に入っていれば、この制約系は解なし。
    for (const auto& pair : differentPairs) {
        checkIndex(pair.first, symbolCount, "Phi constraint");
        checkIndex(pair.second, symbolCount, "Phi constraint");
        if (components.same(pair.first, pair.second)) {
            return {};
        }
    }

    // Union-Findのrootごとに、元の記号をまとめ直す。
    std::map<int, int> componentIndex;
    std::vector<std::vector<int>> componentSymbols;
    for (int symbol = 0; symbol < symbolCount; ++symbol) {
        const int root = components.root(symbol);
        auto found = componentIndex.find(root);
        if (found == componentIndex.end()) {
            const int index = static_cast<int>(componentSymbols.size());
            componentIndex.emplace(root, index);
            componentSymbols.push_back({symbol});
        } else {
            componentSymbols[static_cast<std::size_t>(found->second)].push_back(symbol);
        }
    }

    const int componentCount = static_cast<int>(componentSymbols.size());
    std::vector<std::vector<bool>> forbidden(
        static_cast<std::size_t>(componentCount),
        std::vector<bool>(static_cast<std::size_t>(componentCount), false));

    // 成分同士の「同じ最終クラスへ入れてはいけない」関係を表にする。
    for (const auto& pair : differentPairs) {
        const int left = componentIndex.at(components.root(pair.first));
        const int right = componentIndex.at(components.root(pair.second));
        if (left == right) {
            return {};
        }
        forbidden[static_cast<std::size_t>(left)][static_cast<std::size_t>(right)] = true;
        forbidden[static_cast<std::size_t>(right)][static_cast<std::size_t>(left)] = true;
    }

    std::vector<Phi> answer;
    std::vector<std::vector<int>> groups;

    // restricted-growth-stringと同じ要領で成分を既存クラスまたは新規クラスへ入れ、
    // 重複なしにすべての許される集合分割を列挙する。
    std::function<void(int)> enumerate = [&](int component) {
        if (component == componentCount) {
            std::vector<std::vector<int>> symbolGroups;
            symbolGroups.reserve(groups.size());
            for (const auto& group : groups) {
                std::vector<int> symbols;
                for (const int member : group) {
                    const auto& source = componentSymbols[static_cast<std::size_t>(member)];
                    symbols.insert(symbols.end(), source.begin(), source.end());
                }
                std::sort(symbols.begin(), symbols.end());
                symbolGroups.push_back(std::move(symbols));
            }
            answer.push_back(Phi::fromClasses(registerCount, symbolGroups));
            return;
        }

        // 再帰先では同じgroupsへpush_backするため、range-forでiteratorや
        // 要素参照を保持するとvectorの再確保時に無効になる。
        // 呼出し時点の既存グループ数だけを添字で走査し、再帰から戻るたびに
        // groups[groupIndex]を取り直すことで、無効な参照を使わない。
        const std::size_t existingGroupCount = groups.size();
        for (std::size_t groupIndex = 0; groupIndex < existingGroupCount; ++groupIndex) {
            bool allowed = true;
            for (const int member : groups[groupIndex]) {
                if (forbidden[static_cast<std::size_t>(component)][static_cast<std::size_t>(member)]) {
                    allowed = false;
                    break;
                }
            }
            if (allowed) {
                groups[groupIndex].push_back(component);
                enumerate(component + 1);
                groups[groupIndex].pop_back();
            }
        }

        groups.push_back({component});
        enumerate(component + 1);
        groups.pop_back();
    };

    enumerate(0);
    return answer;
}

} // namespace

RegisterRelation::RegisterRelation() = default;

RegisterRelation RegisterRelation::fromClasses(
    int registerCount,
    const std::vector<std::vector<int>>& classes) {

    RegisterRelation relation;
    relation.registerCount_ = registerCount;
    relation.classOf_ = labelsFromClasses(registerCount, classes, "register relation");
    return relation;
}

RegisterRelation RegisterRelation::fromSuccessors(
    int registerCount,
    const std::vector<int>& successors) {

    RegisterRelation relation;
    relation.registerCount_ = registerCount;
    relation.classOf_ = labelsFromSuccessors(registerCount, successors, "register relation");
    return relation;
}

int RegisterRelation::registerCount() const {
    return registerCount_;
}

bool RegisterRelation::sameClass(int left, int right) const {
    checkIndex(left, registerCount_, "register");
    checkIndex(right, registerCount_, "register");
    return classOf_[static_cast<std::size_t>(left)] == classOf_[static_cast<std::size_t>(right)];
}

std::vector<int> RegisterRelation::successors(int indexBase) const {
    return successorsFromLabels(classOf_, indexBase);
}

std::string RegisterRelation::key() const {
    return keyFromLabels(registerCount_, classOf_);
}

bool RegisterRelation::operator==(const RegisterRelation& other) const {
    return registerCount_ == other.registerCount_ && key() == other.key();
}

bool RegisterRelation::operator!=(const RegisterRelation& other) const {
    return !(*this == other);
}

Phi::Phi() = default;

Phi::Phi(int identifier, int registerCount)
    : id(identifier),
      registerCount_(registerCount),
      classOf_(static_cast<std::size_t>(2 * registerCount + 1)) {
    if (registerCount < 0) {
        throw std::invalid_argument("register count cannot be negative");
    }
    std::iota(classOf_.begin(), classOf_.end(), 0);
}

void Phi::init(const std::vector<std::vector<int>>& classes) {
    classOf_ = labelsFromClasses(symbolCount(), classes, "Phi");
}

Phi Phi::fromClasses(
    int registerCount,
    const std::vector<std::vector<int>>& classes,
    int identifier) {

    Phi result(identifier, registerCount);
    result.init(classes);
    return result;
}

Phi Phi::fromSuccessors(
    int registerCount,
    const std::vector<int>& successors,
    int identifier) {

    Phi result(identifier, registerCount);
    result.classOf_ = labelsFromSuccessors(result.symbolCount(), successors, "Phi");
    return result;
}

int Phi::registerCount() const {
    return registerCount_;
}

int Phi::symbolCount() const {
    return 2 * registerCount_ + 1;
}

int Phi::topIndex() const {
    return 2 * registerCount_;
}

bool Phi::sameClass(int left, int right) const {
    checkIndex(left, symbolCount(), "Phi symbol");
    checkIndex(right, symbolCount(), "Phi symbol");
    return classOf_[static_cast<std::size_t>(left)] == classOf_[static_cast<std::size_t>(right)];
}

std::vector<int> Phi::getClass(int symbol) const {
    checkIndex(symbol, symbolCount(), "Phi symbol");
    std::vector<int> answer;
    for (int candidate = 0; candidate < symbolCount(); ++candidate) {
        if (sameClass(symbol, candidate)) {
            answer.push_back(candidate);
        }
    }
    return answer;
}

std::vector<int> Phi::successors(int indexBase) const {
    return successorsFromLabels(classOf_, indexBase);
}

std::string Phi::key() const {
    return keyFromLabels(registerCount_, classOf_);
}

Phi Phi::inverse() const {
    // 遷移前 x_i と遷移後 x'_i を交換する。topだけはそのまま残す。
    std::vector<std::vector<int>> classes;
    std::set<int> visited;
    for (int symbol = 0; symbol < symbolCount(); ++symbol) {
        if (visited.count(symbol) != 0U) {
            continue;
        }
        std::vector<int> inverseClass;
        for (const int member : getClass(symbol)) {
            visited.insert(member);
            if (member < registerCount_) {
                inverseClass.push_back(registerCount_ + member);
            } else if (member < 2 * registerCount_) {
                inverseClass.push_back(member - registerCount_);
            } else {
                inverseClass.push_back(member);
            }
        }
        classes.push_back(std::move(inverseClass));
    }
    return fromClasses(registerCount_, classes);
}

RegisterRelation Phi::latter() const {
    // x'_1,...,x'_k の間の関係だけを取り出し、添字を x_1,...,x_k へ戻す。
    std::vector<std::vector<int>> classes;
    std::set<int> visited;
    for (int index = 0; index < registerCount_; ++index) {
        if (visited.count(index) != 0U) {
            continue;
        }
        std::vector<int> group;
        for (int other = 0; other < registerCount_; ++other) {
            if (sameClass(registerCount_ + index, registerCount_ + other)) {
                visited.insert(other);
                group.push_back(other);
            }
        }
        classes.push_back(std::move(group));
    }
    return RegisterRelation::fromClasses(registerCount_, classes);
}

bool Phi::operator==(const Phi& other) const {
    return registerCount_ == other.registerCount_ && key() == other.key();
}

bool Phi::operator!=(const Phi& other) const {
    return !(*this == other);
}

void Phi::print(std::ostream& output) const {
    output << '{';
    std::set<int> visited;
    bool firstClass = true;
    for (int symbol = 0; symbol < symbolCount(); ++symbol) {
        if (visited.count(symbol) != 0U) {
            continue;
        }
        if (!firstClass) {
            output << ", ";
        }
        firstClass = false;
        output << '{';
        const std::vector<int> members = getClass(symbol);
        for (std::size_t index = 0; index < members.size(); ++index) {
            if (index != 0U) {
                output << ',';
            }
            const int member = members[index];
            visited.insert(member);
            if (member < registerCount_) {
                output << 'x' << (member + 1);
            } else if (member < 2 * registerCount_) {
                output << "x'" << (member - registerCount_ + 1);
            } else {
                output << "top";
            }
        }
        output << '}';
    }
    output << '}';
}

void Phi::checkSameRegisterCount(const Phi& first, const Phi& second) {
    if (first.registerCount_ != second.registerCount_) {
        throw std::invalid_argument("Phi operands have different register counts");
    }
}

std::vector<Phi> Phi::composePre(const Phi& first, const Phi& second) {
    checkSameRegisterCount(first, second);
    const int k = first.registerCount_;
    const int top = 2 * k;

    // Definition 3.2 (linked): firstのx'側とsecondのx側が一致しなければ合成不能。
    for (int i = 0; i < k; ++i) {
        for (int j = 0; j < k; ++j) {
            if (first.sameClass(k + i, k + j) != second.sameClass(i, j)) {
                return {};
            }
        }
    }

    ConstraintBuilder constraints(2 * k + 1);

    // Definition 3.3 (consistency):
    // 結果の左側とtopはfirstから、右側はsecondから引き継ぐ。
    for (int i = 0; i < k; ++i) {
        for (int j = i + 1; j < k; ++j) {
            constraints.exact(i, j, first.sameClass(i, j));
            constraints.exact(k + i, k + j, second.sameClass(k + i, k + j));
        }
        constraints.exact(i, top, first.sameClass(i, top));
    }

    // Definition 3.3 (transitivity):
    // firstの x--x'_middle と secondの x_middle--x' をつなぐ。
    // topもfirst側の記号として同じ計算に含める。
    for (int left : [&]() {
             std::vector<int> values(static_cast<std::size_t>(k + 1));
             std::iota(values.begin(), values.begin() + k, 0);
             values[static_cast<std::size_t>(k)] = top;
             return values;
         }()) {
        for (int j = 0; j < k; ++j) {
            for (int middle = 0; middle < k; ++middle) {
                constraints.transitiveConstraint(
                    left,
                    k + j,
                    first.sameClass(left, k + middle),
                    second.sameClass(middle, k + j));
            }
        }
    }

    return solveConstraints(k, constraints.equalPairs, constraints.differentPairs);
}

std::vector<Phi> Phi::composeMiddle(const Phi& first, const Phi& second) {
    checkSameRegisterCount(first, second);
    const int k = first.registerCount_;
    const int top = 2 * k;

    // IEICE Definition 3.2, Conditions (2)(3):
    // 中間レジスタ間の関係と、同じstack-top値との関係が一致する必要がある。
    for (int i = 0; i < k; ++i) {
        for (int j = 0; j < k; ++j) {
            if (first.sameClass(k + i, k + j) != second.sameClass(i, j)) {
                return {};
            }
        }
        if (first.sameClass(k + i, top) != second.sameClass(i, top)) {
            return {};
        }
    }

    ConstraintBuilder constraints(2 * k + 1);

    // Conditions (1)(4): 左端はfirst、右端はsecondの関係を保つ。
    // Conditions (6)(7): 中間レジスタ、または共通topを経由して
    // 左端と右端の等値・非等値関係を決定する。
    for (int i = 0; i < k; ++i) {
        for (int j = i + 1; j < k; ++j) {
            constraints.exact(i, j, first.sameClass(i, j));
            constraints.exact(k + i, k + j, second.sameClass(k + i, k + j));
        }
    }

    for (int i = 0; i < k; ++i) {
        for (int j = 0; j < k; ++j) {
            for (int middle = 0; middle < k; ++middle) {
                constraints.transitiveConstraint(
                    i,
                    k + j,
                    first.sameClass(i, k + middle),
                    second.sameClass(middle, k + j));
            }
            constraints.transitiveConstraint(
                i,
                k + j,
                first.sameClass(i, top),
                second.sameClass(top, k + j));
        }
    }

    return solveConstraints(k, constraints.equalPairs, constraints.differentPairs);
}

std::vector<Phi> Phi::composeRight(const Phi& first, const Phi& second) {
    checkSameRegisterCount(first, second);
    const int k = first.registerCount_;
    const int top = 2 * k;

    // Condition (2): 中間レジスタ間の関係だけを一致させる。
    // right compositionでは2つの遷移が読むtop値は同じとは限らない。
    for (int i = 0; i < k; ++i) {
        for (int j = 0; j < k; ++j) {
            if (first.sameClass(k + i, k + j) != second.sameClass(i, j)) {
                return {};
            }
        }
    }

    ConstraintBuilder constraints(2 * k + 1);

    // Conditions (1)(4)(5): 結果のtop関係はsecond側から引き継ぐ。
    // Conditions (6)(8): 中間レジスタを経由して、左-右および左-topを決める。
    for (int i = 0; i < k; ++i) {
        for (int j = i + 1; j < k; ++j) {
            constraints.exact(i, j, first.sameClass(i, j));
            constraints.exact(k + i, k + j, second.sameClass(k + i, k + j));
        }
        constraints.exact(k + i, top, second.sameClass(k + i, top));
    }

    for (int i = 0; i < k; ++i) {
        for (int j = 0; j < k; ++j) {
            for (int middle = 0; middle < k; ++middle) {
                constraints.transitiveConstraint(
                    i,
                    k + j,
                    first.sameClass(i, k + middle),
                    second.sameClass(middle, k + j));
            }
        }
        for (int middle = 0; middle < k; ++middle) {
            constraints.transitiveConstraint(
                i,
                top,
                first.sameClass(i, k + middle),
                second.sameClass(middle, top));
        }
    }

    return solveConstraints(k, constraints.equalPairs, constraints.differentPairs);
}

std::vector<Phi> Phi::enumerateAllPhi(int registerCount) {
    // 制約を1つも与えない場合、2k+1記号のすべての集合分割（Bell数個）になる。
    return solveConstraints(registerCount, {}, {});
}

std::vector<Phi> Phi::satisfying(
    int registerCount,
    const std::vector<std::pair<int, int>>& equalPairs,
    const std::vector<std::pair<int, int>>& differentPairs) {

    return solveConstraints(registerCount, equalPairs, differentPairs);
}
