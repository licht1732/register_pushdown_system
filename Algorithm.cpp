#include "Algorithm.h"
#include "SaturationValidation.h"

#include <algorithm>
#include <chrono>
#include <deque>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace {

using Composition = std::vector<Phi> (*)(const Phi&, const Phi&);
using CompositionCache = std::map<std::string, std::vector<Phi>>;

// 等価関係の合成は同じ組合せで何度も呼ばれる。
// Bell数に比例して重い処理なので、演算名と2つのPhiをキーに結果を保存する。
const std::vector<Phi>& cachedComposition(
    CompositionCache& cache,
    const char* operation,
    const Phi& first,
    const Phi& second,
    Composition compose) {

    const std::string key = std::string(operation) + '|' + first.key() + '|' + second.key();
    const auto found = cache.find(key);
    if (found != cache.end()) {
        return found->second;
    }
    return cache.emplace(key, compose(first, second)).first->second;
}

// 卒論 Definition 3.2 の linked 判定。
// 1本目の遷移後のレジスタ関係と、2本目の遷移前の関係が一致するか調べる。
bool linkedForPre(const Phi& first, const Phi& second) {
    const int k = first.registerCount();
    if (k != second.registerCount()) {
        return false;
    }
    for (int i = 0; i < k; ++i) {
        for (int j = 0; j < k; ++j) {
            if (first.sameClass(k + i, k + j) != second.sameClass(i, j)) {
                return false;
            }
        }
    }
    return true;
}

// PhiをRAへ登録してから遷移を追加する共通処理。
// RA::addPhi / addTransition は意味的に同じ要素を重複登録しない。
bool addTransition(RA& automaton, int from, const Phi& phi, int to) {
    const int phiId = automaton.addPhi(phi);
    return automaton.addTransition({from, phiId, to});
}

// answer.delta は飽和中に末尾へ追加するだけなので、vectorの添字を
// 安定した遷移番号として使える。vector要素への参照は再確保で無効に
// なるため保持せず、始点・終点ごとに添字だけを記録する。
class TransitionIndex {
public:
    explicit TransitionIndex(RA& automaton) : automaton_(automaton) {
        for (std::size_t index = 0; index < automaton_.delta.size(); ++index) {
            indexTransition(index);
        }
    }

    std::optional<std::size_t> insert(int from, const Phi& phi, int to) {
        const int phiId = automaton_.addPhi(phi);
        if (!automaton_.addTransition({from, phiId, to})) {
            return std::nullopt;
        }

        const std::size_t index = automaton_.delta.size() - 1U;
        indexTransition(index);
        return index;
    }

    std::vector<std::size_t> outgoing(int state) const {
        const auto found = outgoing_.find(state);
        return found == outgoing_.end() ? std::vector<std::size_t>{} : found->second;
    }

    std::vector<std::size_t> incoming(int state) const {
        const auto found = incoming_.find(state);
        return found == incoming_.end() ? std::vector<std::size_t>{} : found->second;
    }

private:
    void indexTransition(std::size_t index) {
        const RATransition transition = automaton_.delta[index];
        outgoing_[transition.from].push_back(index);
        incoming_[transition.to].push_back(index);
    }

    RA& automaton_;
    std::map<int, std::vector<std::size_t>> outgoing_;
    std::map<int, std::vector<std::size_t>> incoming_;
};

struct PreWorkItem {
    RuleKind kind = RuleKind::Pop;
    std::size_t ruleIndex = 0;
    std::size_t firstTransitionIndex = 0;
    std::size_t secondTransitionIndex = 0;

    bool operator<(const PreWorkItem& other) const {
        return std::tie(kind, ruleIndex, firstTransitionIndex, secondTransitionIndex)
            < std::tie(
                other.kind,
                other.ruleIndex,
                other.firstTransitionIndex,
                other.secondTransitionIndex);
    }
};

struct PostWorkItem {
    std::size_t ruleIndex = 0;
    std::size_t firstTransitionIndex = 0;

    bool operator<(const PostWorkItem& other) const {
        return std::tie(ruleIndex, firstTransitionIndex)
            < std::tie(other.ruleIndex, other.firstTransitionIndex);
    }
};

void initializeTrace(SaturationTrace* trace, const RA& input) {
    if (trace == nullptr) {
        return;
    }
    *trace = {};
    trace->inputTransitions = input.delta.size();
    trace->inputAcceptingConditions = input.acceptingConditions.size();
}

void setInitialTraceCounts(SaturationTrace* trace, const RA& initialAutomaton) {
    if (trace == nullptr) {
        return;
    }
    trace->initialTransitions = initialAutomaton.delta.size();
    trace->initialAcceptingConditions = initialAutomaton.acceptingConditions.size();
}

void updateMaximumPending(SaturationTrace* trace, std::size_t pending) {
    if (trace != nullptr) {
        trace->maximumPendingWorkItems =
            std::max(trace->maximumPendingWorkItems, pending);
    }
}

void recordProductiveStep(
    SaturationTrace* trace,
    std::size_t ruleIndex,
    RuleKind ruleKind,
    std::vector<std::size_t> premiseTransitionIndices,
    std::size_t transitionsBefore,
    std::size_t acceptingConditionsBefore,
    const RA& answer) {

    if (trace == nullptr
        || (transitionsBefore == answer.delta.size()
            && acceptingConditionsBefore == answer.acceptingConditions.size())) {
        return;
    }

    SaturationStep step;
    step.ruleIndex = ruleIndex;
    step.ruleKind = ruleKind;
    step.premiseTransitionIndices = std::move(premiseTransitionIndices);
    step.addedTransitions = answer.delta.size() - transitionsBefore;
    step.addedAcceptingConditions =
        answer.acceptingConditions.size() - acceptingConditionsBefore;
    trace->productiveSteps.push_back(std::move(step));
}

int nextUnusedState(const RA& automaton) {
    if (automaton.states.empty()) {
        return 0;
    }
    return *automaton.states.rbegin() + 1;
}

} // namespace

RA Algorithm::preStar(
    const RPDS& rpds,
    const RA& input,
    SaturationTrace* trace) const {

    return preStar(rpds, input, true, trace);
}

namespace {

template<bool retainOccurrences, bool collectDetails = false>
RA preStarImpl(
    const RPDS& rpds,
    const RA& input,
    bool requireNoIncomingInitialTransitions,
    SaturationTrace* trace,
    ExplicitMetrics* metrics,
    ExplicitDetails* details = nullptr) {

    using Clock = std::chrono::steady_clock;
    const auto start = metrics ? Clock::now() : Clock::time_point{};
    validateInputs(rpds, input, requireNoIncomingInitialTransitions);
    initializeTrace(trace, input);

    // Algorithm 1, Line 1: A0 := A。
    // 入力RAを直接変更せず、コピーへ新しい遷移を追加していく。
    RA answer = input;
    std::vector<RATransition> occurrences;
    if constexpr (retainOccurrences) {
        occurrences = input.delta;
    }
    CompositionCache cache;
    auto composePre = [&](const Phi& first, const Phi& second) -> const std::vector<Phi>& {
        if constexpr (collectDetails) ++details->compositionRequests;
        return cachedComposition(cache, "pre", first, second, &Phi::composePre);
    };

    TransitionIndex transitionIndex(answer);
    setInitialTraceCounts(trace, answer);

    // 全規則・全遷移を反復ごとに走査する代わりに、論文のLines 3, 5, 8で
    // 「1つ選ぶ」組を作業項目にする。生成遷移が意味的に新しかったときだけ、
    // その遷移から新しく成立する組を末尾へ追加する。
    std::map<int, std::vector<std::size_t>> replaceRulesByTarget;
    std::map<int, std::vector<std::size_t>> pushRulesByTarget;
    std::deque<PreWorkItem> pending;
    std::set<PreWorkItem> scheduled;

    auto schedule = [&](const PreWorkItem& item) {
        if (scheduled.insert(item).second) {
            pending.push_back(item);
            updateMaximumPending(trace, pending.size());
        }
    };

    for (std::size_t ruleIndex = 0; ruleIndex < rpds.rules.size(); ++ruleIndex) {
        const Rule& rule = rpds.rules[ruleIndex];
        if (rule.kind() == RuleKind::Pop) {
            // popはRA遷移に依存しないため、規則ごとに一度だけ処理する。
            schedule({RuleKind::Pop, ruleIndex, 0, 0});
        } else if (rule.kind() == RuleKind::Replace) {
            replaceRulesByTarget[rule.q2].push_back(ruleIndex);
        } else {
            pushRulesByTarget[rule.q2].push_back(ruleIndex);
        }
    }

    auto scheduleDependenciesOfTransition = [&](std::size_t transitionNumber) {
        const RATransition transition = answer.delta[transitionNumber];

        const auto replaceRules = replaceRulesByTarget.find(transition.from);
        if (replaceRules != replaceRulesByTarget.end()) {
            for (const std::size_t ruleIndex : replaceRules->second) {
                schedule({RuleKind::Replace, ruleIndex, transitionNumber, 0});
            }
        }

        // 新規遷移をpushの1本目として使う場合。
        const auto firstRules = pushRulesByTarget.find(transition.from);
        if (firstRules != pushRulesByTarget.end()) {
            const std::vector<std::size_t> secondTransitions =
                transitionIndex.outgoing(transition.to);
            for (const std::size_t ruleIndex : firstRules->second) {
                for (const std::size_t secondTransition : secondTransitions) {
                    schedule({
                        RuleKind::Push,
                        ruleIndex,
                        transitionNumber,
                        secondTransition});
                }
            }
        }

        // 新規遷移をpushの2本目として使う場合。こちらを省くと、先に存在した
        // q->q' と後から追加された q'->q'' の組を取りこぼす。
        const std::vector<std::size_t> firstTransitions =
            transitionIndex.incoming(transition.from);
        for (const std::size_t firstTransitionNumber : firstTransitions) {
            const RATransition firstTransition = answer.delta[firstTransitionNumber];
            const auto secondRules = pushRulesByTarget.find(firstTransition.from);
            if (secondRules == pushRulesByTarget.end()) {
                continue;
            }
            for (const std::size_t ruleIndex : secondRules->second) {
                schedule({
                    RuleKind::Push,
                    ruleIndex,
                    firstTransitionNumber,
                    transitionNumber});
            }
        }
    };

    // 規則の索引と前提不要のpopのキュー登録までが準備。
    // δ0からの作業項目の生成と、popを含む規則の適用は飽和時間に含める。
    const auto initialized = metrics ? Clock::now() : Clock::time_point{};
    for (std::size_t transitionNumber = 0;
         transitionNumber < answer.delta.size();
         ++transitionNumber) {
        scheduleDependenciesOfTransition(transitionNumber);
    }

    auto insertAndSchedule = [&](int from, const Phi& phi, int to) {
        if constexpr (collectDetails) ++details->candidates;
        // Only the untimed output run records candidates before insertion.
        // The timed specialization compiles without this recording code.
        if constexpr (retainOccurrences) {
            occurrences.push_back({from, answer.addPhi(phi), to});
        }
        const std::optional<std::size_t> inserted = transitionIndex.insert(from, phi, to);
        if (inserted.has_value()) {
            scheduleDependenciesOfTransition(*inserted);
        }
    };

    // FIFOは論文で未指定の「どの成立済みの組を次に選ぶか」だけを固定する。
    // 1項目の処理中に得たδnewはRAへunionされ、その依存項目は現在の項目が
    // 終わった後に処理されるため、Algorithm 1のh→h+1に対応する。
    while (!pending.empty()) {
        if constexpr (collectDetails) details->pendingSizes.push_back(pending.size());
        const PreWorkItem item = pending.front();
        pending.pop_front();
        if (trace != nullptr) {
            ++trace->checkedWorkItems;
        }

        const Rule& rule = rpds.rules[item.ruleIndex];
        const Phi& phi0 = rpds.getPhi(rule.phi);
        const std::size_t transitionsBefore = answer.delta.size();
        const std::size_t acceptingConditionsBefore = answer.acceptingConditions.size();
        std::vector<std::size_t> premises;

        if (item.kind == RuleKind::Pop) {
            if constexpr (collectDetails) ++details->matchedWorkItems;
            // Algorithm 1, Lines 10-11: δnew = {(p,phi0)->q}。
            insertAndSchedule(rule.q1, phi0, rule.q2);
        } else if (item.kind == RuleKind::Replace) {
            premises.push_back(item.firstTransitionIndex);
            const RATransition firstTransition = answer.delta[item.firstTransitionIndex];
            const Phi& phi1 = answer.getPhi(firstTransition.phi);
            const int pushedRegister = rule.gamma[0];

            // Algorithm 1, Lines 7-9 と Definition 3.5。
            if (linkedForPre(phi0, phi1)
                && phi1.sameClass(pushedRegister, phi1.topIndex())) {
                if constexpr (collectDetails) ++details->matchedWorkItems;
                const auto& composed = composePre(phi0, phi1);
                for (const Phi& phi : composed) {
                    insertAndSchedule(rule.q1, phi, firstTransition.to);
                }
            }
        } else {
            premises.push_back(item.firstTransitionIndex);
            premises.push_back(item.secondTransitionIndex);
            const RATransition firstTransition = answer.delta[item.firstTransitionIndex];
            const RATransition secondTransition = answer.delta[item.secondTransitionIndex];
            const Phi& phi1 = answer.getPhi(firstTransition.phi);
            const Phi& phi2 = answer.getPhi(secondTransition.phi);
            const int firstPushedRegister = rule.gamma[0];
            const int secondPushedRegister = rule.gamma[1];

            // Algorithm 1, Lines 4-6 と Definition 3.4。
            bool pushCondition = linkedForPre(phi0, phi1)
                && phi1.sameClass(firstPushedRegister, phi1.topIndex())
                && linkedForPre(phi1, phi2);
            for (int i = 0; pushCondition && i < rpds.k; ++i) {
                if (phi1.sameClass(secondPushedRegister, rpds.k + i)
                    != phi2.sameClass(i, phi2.topIndex())) {
                    pushCondition = false;
                }
            }

            if (pushCondition) {
                if constexpr (collectDetails) ++details->matchedWorkItems;
                const auto& firstComposition = composePre(phi1, phi2);
                for (const Phi& phi12 : firstComposition) {
                    bool phiNewCondition = true;
                    for (int i = 0; i < rpds.k; ++i) {
                        if (phi12.sameClass(secondPushedRegister, rpds.k + i)
                            != phi2.sameClass(phi2.topIndex(), rpds.k + i)) {
                            phiNewCondition = false;
                            break;
                        }
                    }
                    if (!phiNewCondition) {
                        continue;
                    }

                    const auto& finalComposition = composePre(phi0, phi12);
                    for (const Phi& phi : finalComposition) {
                        insertAndSchedule(rule.q1, phi, secondTransition.to);
                    }
                }
            }
        }

        recordProductiveStep(
            trace,
            item.ruleIndex,
            item.kind,
            std::move(premises),
            transitionsBefore,
            acceptingConditionsBefore,
            answer);
    }

    if (metrics) {
        const auto saturated = Clock::now();
        using Milliseconds = std::chrono::duration<double, std::milli>;
        metrics->initializationMs = Milliseconds(initialized - start).count();
        metrics->saturationMs = Milliseconds(saturated - initialized).count();
    }
    if constexpr (retainOccurrences) {
        answer.delta = std::move(occurrences);
    }
    if constexpr (collectDetails) {
        // pre* ごとに空から始まり、ミスのたびに1件登録し削除しない。
        // 空の合成結果をキャッシュする場合も1ミスとして数える。
        details->cacheMisses = cache.size();
        details->cacheHits = details->compositionRequests - details->cacheMisses;
    }
    return answer;
}

} // namespace

RA Algorithm::preStar(
    const RPDS& rpds,
    const RA& input,
    bool requireNoIncomingInitialTransitions,
    SaturationTrace* trace) const {

    return preStar(rpds, input, requireNoIncomingInitialTransitions, trace, nullptr);
}

RA Algorithm::preStar(
    const RPDS& rpds,
    const RA& input,
    bool requireNoIncomingInitialTransitions,
    SaturationTrace* trace,
    ExplicitMetrics* metrics) const {

    return preStarImpl<false>(rpds, input, requireNoIncomingInitialTransitions, trace, metrics);
}

RA Algorithm::preStarDetailed(
    const RPDS& rpds,
    const RA& input,
    bool requireNoIncomingInitialTransitions,
    ExplicitDetails& details) const {

    details = {};
    return preStarImpl<false, true>(
        rpds, input, requireNoIncomingInitialTransitions, &details.trace, nullptr, &details);
}

RA Algorithm::preStarWithOccurrences(
    const RPDS& rpds,
    const RA& input,
    bool requireNoIncomingInitialTransitions) const {

    return preStarImpl<true>(rpds, input, requireNoIncomingInitialTransitions, nullptr, nullptr);
}

RA Algorithm::postStar(
    const RPDS& rpds,
    const RA& input,
    SaturationTrace* trace) const {

    validateInputs(rpds, input, true);
    initializeTrace(trace, input);
    RA answer = input;
    CompositionCache cache;

    // push規則ごとに、論文で <r> と書かれている中間状態を記録する。
    std::vector<int> intermediateState(rpds.rules.size(), -1);
    int nextState = nextUnusedState(answer);

    // Algorithm 2, Line 2:
    // push規則ごとに中間状態 <r> と1本目のRA遷移を先に作る。
    // この遷移はレジスタ値を変えず、最初にpushされた j1 の値だけを読む。
    for (std::size_t ruleIndex = 0; ruleIndex < rpds.rules.size(); ++ruleIndex) {
        const Rule& rule = rpds.rules[ruleIndex];
        if (rule.kind() != RuleKind::Push) {
            continue;
        }

        const int middle = nextState++;
        intermediateState[ruleIndex] = middle;
        answer.addState(middle);

        std::vector<std::pair<int, int>> equalPairs;
        for (int registerIndex = 0; registerIndex < rpds.k; ++registerIndex) {
            // x_s == x'_s: この補助遷移では全レジスタを保存する。
            equalPairs.emplace_back(registerIndex, rpds.k + registerIndex);
        }
        // top == x_j1: スタック先頭は1番目にpushされたレジスタ値。
        equalPairs.emplace_back(2 * rpds.k, rule.gamma[0]);

        for (const Phi& phi : Phi::satisfying(rpds.k, equalPairs)) {
            (void)addTransition(answer, rule.q2, phi, middle);
        }
    }

    // ここまでが論文Line 2のA0。以降に追加された遷移・受理条件だけが
    // Algorithm 2の反復で得られた差分になる。
    TransitionIndex transitionIndex(answer);
    setInitialTraceCounts(trace, answer);

    std::map<int, std::vector<std::size_t>> rulesBySource;
    std::map<int, std::vector<std::size_t>> popRulesBySource;
    for (std::size_t ruleIndex = 0; ruleIndex < rpds.rules.size(); ++ruleIndex) {
        const Rule& rule = rpds.rules[ruleIndex];
        rulesBySource[rule.q1].push_back(ruleIndex);
        if (rule.kind() == RuleKind::Pop) {
            popRulesBySource[rule.q1].push_back(ruleIndex);
        }
    }

    // 1項目はAlgorithm 2 Line 5の選択 (RPDS規則r, RAの1本目r1)。
    // popでは後からr2や受理条件が増えるため、同じ選択を再登録できる。
    std::deque<PostWorkItem> pending;
    std::set<PostWorkItem> queued;
    std::set<PostWorkItem> completedSingleTransitionItems;
    std::set<std::tuple<std::size_t, std::size_t, std::size_t>> processedPopTriples;
    std::set<PostWorkItem> processedPopAcceptingConditions;

    auto schedule = [&](const PostWorkItem& item) {
        const RuleKind kind = rpds.rules[item.ruleIndex].kind();
        if (kind != RuleKind::Pop
            && completedSingleTransitionItems.count(item) != 0U) {
            return;
        }
        if (queued.insert(item).second) {
            pending.push_back(item);
            updateMaximumPending(trace, pending.size());
        }
    };

    auto scheduleDependenciesOfTransition = [&](std::size_t transitionNumber) {
        const RATransition transition = answer.delta[transitionNumber];

        // 新規遷移をLine 5のr1として使う。
        const auto sourceRules = rulesBySource.find(transition.from);
        if (sourceRules != rulesBySource.end()) {
            for (const std::size_t ruleIndex : sourceRules->second) {
                schedule({ruleIndex, transitionNumber});
            }
        }

        // 新規遷移をpopのr2として使う。既に処理済みのr1との組も再び
        // 有効になるため、r1の作業項目を再登録する。
        const std::vector<std::size_t> firstTransitions =
            transitionIndex.incoming(transition.from);
        for (const std::size_t firstTransitionNumber : firstTransitions) {
            const RATransition firstTransition = answer.delta[firstTransitionNumber];
            const auto popRules = popRulesBySource.find(firstTransition.from);
            if (popRules == popRulesBySource.end()) {
                continue;
            }
            for (const std::size_t ruleIndex : popRules->second) {
                schedule({ruleIndex, firstTransitionNumber});
            }
        }
    };

    auto scheduleDependenciesOfAcceptingCondition =
        [&](const AcceptCondition& condition) {
            // 新しいAcc条件により、以前は受理条件を満たさなかったpopのr1が
            // 有効になる。finalStatesは静的なワイルドカードなので、r1を
            // 最初に処理した時点で既に検査される。
            const std::vector<std::size_t> firstTransitions =
                transitionIndex.incoming(condition.state);
            for (const std::size_t firstTransitionNumber : firstTransitions) {
                const RATransition firstTransition = answer.delta[firstTransitionNumber];
                const Phi& phi1 = answer.getPhi(firstTransition.phi);
                if (phi1.latter() != condition.relation) {
                    continue;
                }
                const auto popRules = popRulesBySource.find(firstTransition.from);
                if (popRules == popRulesBySource.end()) {
                    continue;
                }
                for (const std::size_t ruleIndex : popRules->second) {
                    schedule({ruleIndex, firstTransitionNumber});
                }
            }
        };

    // A0の全遷移から、最初のLine 5選択を作る。
    for (std::size_t transitionNumber = 0;
         transitionNumber < answer.delta.size();
         ++transitionNumber) {
        scheduleDependenciesOfTransition(transitionNumber);
    }

    auto insertTransitionAndSchedule = [&](int from, const Phi& phi, int to) {
        const std::optional<std::size_t> inserted = transitionIndex.insert(from, phi, to);
        if (inserted.has_value()) {
            scheduleDependenciesOfTransition(*inserted);
        }
    };

    auto insertAcceptingConditionAndSchedule =
        [&](int state, const RegisterRelation& relation) {
            if (!answer.addAcceptCondition(state, relation)) {
                return;
            }
            // vector再確保の影響を受けないよう値をコピーして渡す。
            const AcceptCondition inserted = answer.acceptingConditions.back();
            scheduleDependenciesOfAcceptingCondition(inserted);
        };

    while (!pending.empty()) {
        const PostWorkItem item = pending.front();
        pending.pop_front();
        // 処理開始前にqueuedから外す。処理中に新しいr2/Accが生じた場合、
        // 同じpop選択を次の反復として再登録できるようにするため。
        queued.erase(item);
        if (trace != nullptr) {
            ++trace->checkedWorkItems;
        }

        const Rule& rule = rpds.rules[item.ruleIndex];
        if (rule.kind() != RuleKind::Pop) {
            // push/replaceはr1だけに依存するので同じ組を一度だけ処理する。
            if (!completedSingleTransitionItems.insert(item).second) {
                continue;
            }
        }

        const RATransition firstTransition = answer.delta[item.firstTransitionIndex];
        const Phi& phi0 = rpds.getPhi(rule.phi);
        const Phi& phi1 = answer.getPhi(firstTransition.phi);
        const Phi inversePhi0 = phi0.inverse();
        const auto& middleComposition = cachedComposition(
            cache, "middle", inversePhi0, phi1, &Phi::composeMiddle);

        const std::size_t transitionsBefore = answer.delta.size();
        const std::size_t acceptingConditionsBefore = answer.acceptingConditions.size();

        if (rule.kind() == RuleKind::Push) {
            // Algorithm 2, Lines 6-7。
            const int secondPushedRegister = rule.gamma[1];
            for (const Phi& phi : middleComposition) {
                if (phi.sameClass(secondPushedRegister, phi.topIndex())) {
                    insertTransitionAndSchedule(
                        intermediateState[item.ruleIndex],
                        phi,
                        firstTransition.to);
                }
            }
        } else if (rule.kind() == RuleKind::Replace) {
            // Algorithm 2, Lines 8-9。
            const int pushedRegister = rule.gamma[0];
            for (const Phi& phi : middleComposition) {
                if (phi.sameClass(pushedRegister, phi.topIndex())) {
                    insertTransitionAndSchedule(rule.q2, phi, firstTransition.to);
                }
            }
        } else {
            // Algorithm 2, Lines 10-11: 新しく有効になったAcc条件を一度だけ処理。
            if (processedPopAcceptingConditions.count(item) == 0U
                && answer.hasAcceptCondition(firstTransition.to, phi1.latter())) {
                processedPopAcceptingConditions.insert(item);
                if (!middleComposition.empty()) {
                    insertAcceptingConditionAndSchedule(rule.q2, phi0.latter());
                }
            }

            // popのδnewは、現在のδhにあるr2をすべて対象にする。同じ
            // (r,r1,r2) は集合で記録し、後の再実行では新しいr2だけを合成する。
            const std::vector<std::size_t> secondTransitions =
                transitionIndex.outgoing(firstTransition.to);
            for (const std::size_t secondTransitionNumber : secondTransitions) {
                const auto triple = std::make_tuple(
                    item.ruleIndex,
                    item.firstTransitionIndex,
                    secondTransitionNumber);
                if (!processedPopTriples.insert(triple).second) {
                    continue;
                }

                const RATransition secondTransition =
                    answer.delta[secondTransitionNumber];
                const Phi& phi2 = answer.getPhi(secondTransition.phi);
                for (const Phi& middlePhi : middleComposition) {
                    const auto& rightComposition = cachedComposition(
                        cache, "right", middlePhi, phi2, &Phi::composeRight);
                    for (const Phi& phi : rightComposition) {
                        insertTransitionAndSchedule(rule.q2, phi, secondTransition.to);
                    }
                }
            }
        }

        recordProductiveStep(
            trace,
            item.ruleIndex,
            rule.kind(),
            {item.firstTransitionIndex},
            transitionsBefore,
            acceptingConditionsBefore,
            answer);
    }

    return answer;
}
