#pragma once

#include "RA.h"
#include "RPDS.h"

#include <cstddef>
#include <vector>

struct BDDMetrics {
    double initializationMs = 0; // validation, manager, variables and input encoding
    double saturationMs = 0;
    double restorationMs = 0;    // extract T minus Input into a copy of the input RA
    double pushMs = 0;           // included in saturationMs
    std::size_t rounds = 0;
    long peakNodes = 0;          // Cudd_ReadPeakNodeCount (allocated nodes)
};

RA preStarBDD(const RPDS& rpds, const RA& input,
    bool requireNoIncomingInitialTransitions = true, BDDMetrics* metrics = nullptr);

struct BDDRound {
    std::size_t deltaTransitions = 0; // この反復に入力した差分
    std::size_t addedTransitions = 0; // この反復で新たに得た差分
    std::size_t totalTransitions = 0;
    int nodes = 0;                    // 反復後の累計遷移集合の Cudd_DagSize
    double elapsedMs = 0;             // 詳細取得用の別実行。遷移列挙・ノード計数は除く
};

struct BDDDetails {
    std::size_t initialTransitions = 0; // 入力RAとpopの和集合（第1反復より前）
    std::vector<BDDRound> rounds;
    int finalNodes = 0;                 // 最終遷移集合の Cudd_DagSize
    long peakNodes = 0;                 // マネージャ全体の Cudd_ReadPeakNodeCount
};

RA preStarBDDDetailed(const RPDS& rpds, const RA& input,
    bool requireNoIncomingInitialTransitions, BDDDetails& details);

// The same symbolic composition used in saturation, for checking Definition 3.3.
std::vector<Phi> composePreBDD(const Phi& first, const Phi& second);
