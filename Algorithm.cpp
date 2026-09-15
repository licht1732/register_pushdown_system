#include "Algorithm.h"

#include <algorithm>
#include <map>
#include <stdexcept>
#include <string>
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

void validateInputs(
    const RPDS& rpds,
    const RA& input,
    bool requireNoIncomingInitialTransitions) {

    rpds.validate();
    input.validate(requireNoIncomingInitialTransitions);
    if (rpds.k != input.k) {
        throw std::invalid_argument("RPDS and RA have different register counts");
    }
    if (input.initialStates != rpds.states) {
        throw std::invalid_argument("the RA initial states must equal the RPDS state set P");
    }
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

int nextUnusedState(const RA& automaton) {
    if (automaton.states.empty()) {
        return 0;
    }
    return *automaton.states.rbegin() + 1;
}

} // namespace

RA Algorithm::preStar(const RPDS& rpds, const RA& input) const {
    return preStar(rpds, input, true);
}

RA Algorithm::preStar(
    const RPDS& rpds,
    const RA& input,
    bool requireNoIncomingInitialTransitions) const {

    validateInputs(rpds, input, requireNoIncomingInitialTransitions);

    // 入力RAを直接変更せず、コピーへ新しい遷移を追加していく。
    RA answer = input;
    CompositionCache cache;

    // 1周で新しい遷移が1本も追加されなくなるまで繰り返す。
    // 状態数とPhiの種類は有限なので、必ず不動点へ到達する。
    bool changed = true;
    while (changed) {
        changed = false;

        for (const Rule& rule : rpds.rules) {
            // phi0: 現在処理しているRPDS規則のガード・更新条件。
            const Phi& phi0 = rpds.getPhi(rule.phi);

            // Algorithm 1, Lines 10-11 (pop):
            // (p, phi0) -> (q, epsilon) を、そのままRA遷移 (p, phi0) -> q
            // として追加する。
            if (rule.kind() == RuleKind::Pop) {
                changed = addTransition(answer, rule.q1, phi0, rule.q2) || changed;
                continue;
            }

            const std::vector<RATransition> firstTransitions = answer.getTransitionsFrom(rule.q2);

            // Algorithm 1, Lines 7-9 (replace):
            // RPDS規則の遷移先 q から始まるRA遷移を1本選び、
            // phi0 と phi1 を卒論の Comp で合成する。
            if (rule.kind() == RuleKind::Replace) {
                const int pushedRegister = rule.gamma[0];
                for (const RATransition& firstTransition : firstTransitions) {
                    const Phi& phi1 = answer.getPhi(firstTransition.phi);

                    // replaceで積み直す値は、更新後レジスタ j1 の値でなければならない。
                    if (!linkedForPre(phi0, phi1) || !phi1.sameClass(pushedRegister, phi1.topIndex())) {
                        continue;
                    }
                    const auto& composed = cachedComposition(
                        cache, "pre", phi0, phi1, &Phi::composePre);
                    for (const Phi& phi : composed) {
                        changed = addTransition(answer, rule.q1, phi, firstTransition.to) || changed;
                    }
                }
                continue;
            }

            const int firstPushedRegister = rule.gamma[0];
            const int secondPushedRegister = rule.gamma[1];

            // Algorithm 1, Lines 4-6 (push):
            // pushはスタックへ2値を積むため、RA側では連続する2遷移を選ぶ。
            //   RPDS: p --phi0--> q
            //   RA  : q --phi1--> q' --phi2--> q''
            // 3本を合成し、最終的に p から q'' へのRA遷移を追加する。
            for (const RATransition& firstTransition : firstTransitions) {
                const Phi& phi1 = answer.getPhi(firstTransition.phi);
                if (!linkedForPre(phi0, phi1)
                    || !phi1.sameClass(firstPushedRegister, phi1.topIndex())) {
                    continue;
                }

                const std::vector<RATransition> secondTransitions =
                    answer.getTransitionsFrom(firstTransition.to);
                for (const RATransition& secondTransition : secondTransitions) {
                    const Phi& phi2 = answer.getPhi(secondTransition.phi);
                    if (!linkedForPre(phi1, phi2)) {
                        continue;
                    }

                    bool pushCondition = true;
                    for (int i = 0; i < rpds.k; ++i) {
                        // Definition 3.4 の push 条件:
                        // 2番目に積む値と、次のRA遷移が読むtopの対応を確認する。
                        if (phi1.sameClass(secondPushedRegister, rpds.k + i)
                            != phi2.sameClass(i, phi2.topIndex())) {
                            pushCondition = false;
                            break;
                        }
                    }
                    if (!pushCondition) {
                        continue;
                    }

                    const auto& firstComposition = cachedComposition(
                        cache, "pre", phi1, phi2, &Phi::composePre);
                    for (const Phi& phi12 : firstComposition) {
                        // Definition 3.4 の Phi_new に現れる追加条件を満たす
                        // phi12 だけを残す。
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

                        const auto& finalComposition = cachedComposition(
                            cache, "pre", phi0, phi12, &Phi::composePre);
                        for (const Phi& phi : finalComposition) {
                            changed = addTransition(answer, rule.q1, phi, secondTransition.to) || changed;
                        }
                    }
                }
            }
        }
    }

    return answer;
}

RA Algorithm::postStar(const RPDS& rpds, const RA& input) const {
    validateInputs(rpds, input, true);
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

    // Lines 3-15: 遷移と受理条件が増えなくなるまで飽和させる。
    bool changed = true;
    while (changed) {
        changed = false;

        for (std::size_t ruleIndex = 0; ruleIndex < rpds.rules.size(); ++ruleIndex) {
            const Rule& rule = rpds.rules[ruleIndex];
            const Phi& phi0 = rpds.getPhi(rule.phi);

            // post*ではRPDS遷移を逆向きにRAへ取り込むため、phi0^{-1} を使う。
            const Phi inversePhi0 = phi0.inverse();
            const std::vector<RATransition> firstTransitions = answer.getTransitionsFrom(rule.q1);

            for (const RATransition& firstTransition : firstTransitions) {
                const Phi& phi1 = answer.getPhi(firstTransition.phi);
                const auto& middleComposition = cachedComposition(
                    cache, "middle", inversePhi0, phi1, &Phi::composeMiddle);

                // Algorithm 2, Lines 6-7 (push):
                // Line 2で作った <r> から、2番目にpushされた j2 の値を読んで
                // q' へ進む遷移を追加する。
                if (rule.kind() == RuleKind::Push) {
                    const int secondPushedRegister = rule.gamma[1];
                    for (const Phi& phi : middleComposition) {
                        if (phi.sameClass(secondPushedRegister, phi.topIndex())) {
                            changed = addTransition(
                                answer,
                                intermediateState[ruleIndex],
                                phi,
                                firstTransition.to) || changed;
                        }
                    }
                    continue;
                }

                // Algorithm 2, Lines 8-9 (replace):
                // 更新後の j1 の値がtopになる合成結果だけを追加する。
                if (rule.kind() == RuleKind::Replace) {
                    const int pushedRegister = rule.gamma[0];
                    for (const Phi& phi : middleComposition) {
                        if (phi.sameClass(pushedRegister, phi.topIndex())) {
                            changed = addTransition(answer, rule.q2, phi, firstTransition.to) || changed;
                        }
                    }
                    continue;
                }

                // Algorithm 2, Lines 10-11 (pop):
                // pop後のスタックが空の場合に備えて受理条件を追加する。
                // q' が phi1 の latter image で受理可能なら、RPDS遷移先 q も
                // phi0 の latter image で受理可能になる。
                if (!middleComposition.empty()
                    && answer.hasAcceptCondition(firstTransition.to, phi1.latter())) {
                    changed = answer.addAcceptCondition(rule.q2, phi0.latter()) || changed;
                }

                const std::vector<RATransition> secondTransitions =
                    answer.getTransitionsFrom(firstTransition.to);

                // pop後もスタックに値が残る場合は、次のRA遷移を1本先読みする。
                // (phi0^{-1} o_M phi1) o_R phi2 を計算し、epsilon遷移を
                // 導入せずに q から q'' への1遷移へまとめる。
                for (const RATransition& secondTransition : secondTransitions) {
                    const Phi& phi2 = answer.getPhi(secondTransition.phi);
                    for (const Phi& middlePhi : middleComposition) {
                        const auto& rightComposition = cachedComposition(
                            cache, "right", middlePhi, phi2, &Phi::composeRight);
                        for (const Phi& phi : rightComposition) {
                            changed = addTransition(answer, rule.q2, phi, secondTransition.to) || changed;
                        }
                    }
                }
            }
        }
    }

    return answer;
}
