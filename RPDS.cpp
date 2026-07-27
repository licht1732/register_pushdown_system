#include "RPDS.h"

#include <ostream>
#include <stdexcept>

RPDS::RPDS() = default;

RPDS::RPDS(int registerCount) : k(registerCount) {
    if (k < 0) {
        throw std::invalid_argument("register count cannot be negative");
    }
}

void RPDS::addState(int state) {
    states.insert(state);
}

void RPDS::addPhi(int identifier, const Phi& phi) {
    // Phi IDは規則から参照されるため、同じIDに別の関係を上書きしない。
    if (phi.registerCount() != k) {
        throw std::invalid_argument("RPDS Phi has the wrong register count");
    }
    Phi stored = phi;
    stored.id = identifier;
    const auto found = phis.find(identifier);
    if (found != phis.end() && found->second != stored) {
        throw std::invalid_argument("duplicate RPDS Phi id has a different relation");
    }
    phis[identifier] = std::move(stored);
}

void RPDS::addRule(const Rule& rule) {
    // 入力で規則IDが省略されている場合は、登録順を安定したIDとして使う。
    Rule stored = rule;
    if (stored.id < 0) {
        stored.id = static_cast<int>(rules.size());
    }
    rules.push_back(std::move(stored));
}

const Phi& RPDS::getPhi(int identifier) const {
    const auto found = phis.find(identifier);
    if (found == phis.end()) {
        throw std::out_of_range("RPDS rule references an unknown Phi id");
    }
    return found->second;
}

void RPDS::validate() const {
    // 全規則について、状態・Phi・レジスタ添字の参照先が存在するか確認する。
    if (k < 0) {
        throw std::invalid_argument("register count cannot be negative");
    }
    for (const auto& entry : phis) {
        if (entry.second.registerCount() != k) {
            throw std::invalid_argument("RPDS contains a Phi with the wrong register count");
        }
    }
    for (const Rule& rule : rules) {
        if (states.count(rule.q1) == 0U || states.count(rule.q2) == 0U) {
            throw std::invalid_argument("RPDS rule references an unknown state");
        }
        (void)getPhi(rule.phi);
        (void)rule.kind();
        for (const int index : rule.gamma) {
            if (index < 0 || index >= k) {
                throw std::invalid_argument("RPDS rule contains an out-of-range register index");
            }
        }
    }
}

void RPDS::print(std::ostream& output) const {
    output << "k = " << k << "\nStates:";
    for (const int state : states) {
        output << ' ' << state;
    }
    output << "\nPhi:\n";
    for (const auto& entry : phis) {
        output << "  " << entry.first << " = ";
        entry.second.print(output);
        output << '\n';
    }
    output << "Rules:\n";
    for (const Rule& rule : rules) {
        output << "  (" << rule.q1 << ", phi" << rule.phi << ") -> (" << rule.q2;
        for (const int index : rule.gamma) {
            output << ", " << (index + 1);
        }
        output << ")\n";
    }
}
