#pragma once

#include "RA.h"
#include "RPDS.h"

#include <cstddef>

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

// The same symbolic composition used in saturation, for checking Definition 3.3.
std::vector<Phi> composePreBDD(const Phi& first, const Phi& second);
