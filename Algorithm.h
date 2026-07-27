#pragma once

#include "RA.h"
#include "RPDS.h"

class Algorithm {
public:
    // 入力RAが受理する集合 C から pre*(C) を受理するRAを構成する。
    RA preStar(const RPDS& rpds, const RA& input) const;

    // 入力RAが受理する集合 C から post*(C) を受理するRAを構成する。
    RA postStar(const RPDS& rpds, const RA& input) const;
};
