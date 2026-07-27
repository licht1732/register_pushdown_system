#include "RA.h"

#include <algorithm>
#include <ostream>
#include <stdexcept>

RA::RA() = default;

RA::RA(int registerCount) : k(registerCount) {
    if (k < 0) {
        throw std::invalid_argument("register count cannot be negative");
    }
}

void RA::addState(int state) {
    states.insert(state);
}

void RA::addInitialState(int state) {
    addState(state);
    initialStates.insert(state);
}

void RA::addFinalState(int state) {
    addState(state);
    finalStates.insert(state);
}

void RA::addPhi(int identifier, const Phi& phi) {
    // 外部ファイルで指定されたIDを保ったまま登録する。
    if (phi.registerCount() != k) {
        throw std::invalid_argument("RA Phi has the wrong register count");
    }
    Phi stored = phi;
    stored.id = identifier;
    const auto found = phis.find(identifier);
    if (found != phis.end() && found->second != stored) {
        throw std::invalid_argument("duplicate RA Phi id has a different relation");
    }
    phis[identifier] = std::move(stored);
    nextPhiId_ = std::max(nextPhiId_, identifier + 1);
}

int RA::addPhi(const Phi& phi) {
    // 飽和処理で生成したPhiを意味的に重複排除して登録する。
    // idではなく等価関係そのものを比較する。
    if (phi.registerCount() != k) {
        throw std::invalid_argument("RA Phi has the wrong register count");
    }
    for (const auto& entry : phis) {
        if (entry.second == phi) {
            return entry.first;
        }
    }
    while (phis.count(nextPhiId_) != 0U) {
        ++nextPhiId_;
    }
    const int identifier = nextPhiId_++;
    addPhi(identifier, phi);
    return identifier;
}

const Phi& RA::getPhi(int identifier) const {
    const auto found = phis.find(identifier);
    if (found == phis.end()) {
        throw std::out_of_range("RA transition references an unknown Phi id");
    }
    return found->second;
}

bool RA::containsTransition(const RATransition& transition) const {
    // Phi IDが異なっていても、同じ等価関係を持つ遷移なら重複とみなす。
    const Phi& wanted = getPhi(transition.phi);
    for (const RATransition& current : delta) {
        if (current.from == transition.from && current.to == transition.to && getPhi(current.phi) == wanted) {
            return true;
        }
    }
    return false;
}

bool RA::addTransition(const RATransition& transition) {
    // 状態とPhiの参照が有効であることを確認してから追加する。
    if (states.count(transition.from) == 0U || states.count(transition.to) == 0U) {
        throw std::invalid_argument("RA transition references an unknown state");
    }
    (void)getPhi(transition.phi);
    if (containsTransition(transition)) {
        return false;
    }
    delta.push_back(transition);
    return true;
}

std::vector<RATransition> RA::getTransitionsFrom(int state) const {
    std::vector<RATransition> answer;
    for (const RATransition& transition : delta) {
        if (transition.from == state) {
            answer.push_back(transition);
        }
    }
    return answer;
}

std::vector<RATransition> RA::getTransitionsTo(int state) const {
    std::vector<RATransition> answer;
    for (const RATransition& transition : delta) {
        if (transition.to == state) {
            answer.push_back(transition);
        }
    }
    return answer;
}

bool RA::addAcceptCondition(int state, const RegisterRelation& relation) {
    // 同じ状態・同じレジスタ等値関係の受理条件は1つだけ保持する。
    if (states.count(state) == 0U) {
        throw std::invalid_argument("accepting condition references an unknown state");
    }
    if (relation.registerCount() != k) {
        throw std::invalid_argument("accepting condition has the wrong register count");
    }
    if (hasAcceptCondition(state, relation)) {
        return false;
    }
    acceptingConditions.push_back({state, relation});
    return true;
}

bool RA::hasAcceptCondition(int state, const RegisterRelation& relation) const {
    // final stateはワイルドカードなので、relationに関係なくtrue。
    if (finalStates.count(state) != 0U) {
        return true;
    }
    for (const AcceptCondition& condition : acceptingConditions) {
        if (condition.state == state && condition.relation == relation) {
            return true;
        }
    }
    return false;
}

void RA::validate(bool requireNoIncomingInitialTransitions) const {
    // 構文解析後とアルゴリズム実行前に、参照整合性をまとめて確認する。
    // post*の入力前提が必要な場合だけ、初期状態へ入る遷移も拒否する。
    if (k < 0) {
        throw std::invalid_argument("register count cannot be negative");
    }
    for (const int state : initialStates) {
        if (states.count(state) == 0U) {
            throw std::invalid_argument("RA initial set contains an unknown state");
        }
    }
    for (const int state : finalStates) {
        if (states.count(state) == 0U) {
            throw std::invalid_argument("RA final set contains an unknown state");
        }
    }
    for (const auto& entry : phis) {
        if (entry.second.registerCount() != k) {
            throw std::invalid_argument("RA contains a Phi with the wrong register count");
        }
    }
    for (const RATransition& transition : delta) {
        if (states.count(transition.from) == 0U || states.count(transition.to) == 0U) {
            throw std::invalid_argument("RA transition references an unknown state");
        }
        (void)getPhi(transition.phi);
        if (requireNoIncomingInitialTransitions && initialStates.count(transition.to) != 0U) {
            throw std::invalid_argument("RA has a transition into an initial state (forbidden by the paper)");
        }
    }
    for (const AcceptCondition& condition : acceptingConditions) {
        if (states.count(condition.state) == 0U || condition.relation.registerCount() != k) {
            throw std::invalid_argument("RA contains an invalid accepting condition");
        }
    }
}

void RA::printSummary(std::ostream& output) const {
    output << "RA summary: registers=" << k
           << ", states=" << states.size()
           << ", transitions=" << delta.size()
           << ", phi=" << phis.size()
           << ", final states=" << finalStates.size()
           << ", accepting conditions=" << acceptingConditions.size()
           << '\n';
}
