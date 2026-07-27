#pragma once

#include <cstddef>
#include <vector>

enum class RuleKind {
    Pop,
    Replace,
    Push
};

struct Rule {
    // (q1, phi) -> (q2, gamma) を表す。
    // gammaの長さが0/1/2なら、それぞれpop/replace/push。
    int id = -1;
    int q1 = 0;
    int phi = -1;
    int q2 = 0;

    // レジスタ添字は内部では0始まり。
    std::vector<int> gamma;

    RuleKind kind() const;
};
