#pragma once

#include "Phi.h"

#include <vector>

class Compose {
public:
    static std::vector<Phi> pre(const Phi& left, const Phi& right);
    static std::vector<Phi> middle(const Phi& left, const Phi& right);
    static std::vector<Phi> right(const Phi& left, const Phi& right);
};
