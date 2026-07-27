#pragma once

#include "Phi.h"

#include <iosfwd>
#include <map>
#include <set>
#include <vector>

struct RATransition {
    int from = 0;
    int phi = -1;
    int to = 0;
};

struct AcceptCondition {
    int state = 0;
    RegisterRelation relation;
};

class RA {
public:
    int k = 0;
    std::set<int> states;
    std::set<int> initialStates;

    // ここに含まれる状態はレジスタ関係によらず受理する。
    std::set<int> finalStates;

    // 状態に加えて、レジスタ間の等値関係も指定する。
    std::vector<AcceptCondition> acceptingConditions;

    std::map<int, Phi> phis;
    std::vector<RATransition> delta;

    RA();
    explicit RA(int registerCount);

    void addState(int state);
    void addInitialState(int state);
    void addFinalState(int state);

    void addPhi(int id, const Phi& phi);
    int addPhi(const Phi& phi);
    const Phi& getPhi(int id) const;

    bool addTransition(const RATransition& transition);
    bool containsTransition(const RATransition& transition) const;
    std::vector<RATransition> getTransitionsFrom(int state) const;
    std::vector<RATransition> getTransitionsTo(int state) const;

    bool addAcceptCondition(int state, const RegisterRelation& relation);
    bool hasAcceptCondition(int state, const RegisterRelation& relation) const;

    void validate(bool requireNoIncomingInitialTransitions = true) const;
    void printSummary(std::ostream& output) const;

private:
    // 自動生成Phiへ割り当てる次の候補ID。
    int nextPhiId_ = 0;
};
