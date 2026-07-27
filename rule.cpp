#include "rule.h"

#include <stdexcept>

RuleKind Rule::kind() const {
    if (gamma.empty()) {
        return RuleKind::Pop;
    }
    if (gamma.size() == 1U) {
        return RuleKind::Replace;
    }
    if (gamma.size() == 2U) {
        return RuleKind::Push;
    }
    throw std::logic_error("an RPDS rule must push zero, one, or two registers");
}
