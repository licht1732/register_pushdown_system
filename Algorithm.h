#pragma once

#include "RA.h"
#include "RPDS.h"

class Algorithm {
public:
    // 卒業論文 Algorithm 1:
    // 入力RAが受理する集合 C から pre*(C) を受理するRAを構成する。
    // 通常は論文の入力前提どおり初期状態へ入る遷移を拒否する。
    // 卒論第6章の実験1を再現するときだけ、第3引数をfalseにする。
    RA preStar(const RPDS& rpds, const RA& input) const;

    RA preStar(
        const RPDS& rpds,
        const RA& input,
        bool requireNoIncomingInitialTransitions) const;

    // IEICE論文 Algorithm 2:
    // 入力RAが受理する集合 C から post*(C) を受理するRAを構成する。
    RA postStar(const RPDS& rpds, const RA& input) const;
};
