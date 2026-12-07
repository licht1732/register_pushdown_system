#pragma once

#include "RA.h"
#include "RPDS.h"

#include <cstddef>
#include <filesystem>

// Save both final RAs and explicit candidates with duplicates after all timed runs.
// Optionally reconstruct the thesis Experiment 2
// candidate counts with repeated transitions. Returns the candidate row count
// including input, or zero when the optional thesis reconstruction is disabled.
std::size_t savePreStarResults(
    const RPDS& rpds,
    const RA& input,
    const RA& explicitResult,
    const RA& bddResult,
    bool requireNoIncomingInitialTransitions,
    const std::filesystem::path& directory,
    bool thesisCandidates = false);
