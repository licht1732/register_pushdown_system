#pragma once

#include "Phi.h"
#include "rule.h"

#include <iosfwd>
#include <map>
#include <set>
#include <vector>

class RPDS {
public:
    // k: レジスタ数、states: P、phis: 使用する等価関係、rules: Delta。
    int k = 0;
    std::set<int> states;
    std::map<int, Phi> phis;
    std::vector<Rule> rules;

    RPDS();
    explicit RPDS(int registerCount);

    void addState(int state);
    void addPhi(int id, const Phi& phi);
    void addRule(const Rule& rule);

    const Phi& getPhi(int id) const;
    void validate() const;
    void print(std::ostream& output) const;
};
