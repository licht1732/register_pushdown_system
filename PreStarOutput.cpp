#include "PreStarOutput.h"

#include "Algorithm.h"
#include "PreStarComparison.h"
#include "SaturationValidation.h"
#include "ThesisCandidates.h"
#include "parser.h"

#include <optional>

std::size_t savePreStarResults(
    const RPDS& rpds,
    const RA& input,
    const RA& explicitResult,
    const RA& bddResult,
    bool requireNoIncomingInitialTransitions,
    const std::filesystem::path& directory,
    bool thesisCandidates) {

    pre_comparison::requireSameResult(explicitResult, bddResult);
    validateInputs(rpds, input, requireNoIncomingInitialTransitions);
    const RA occurrences = Algorithm{}.preStarWithOccurrences(
        rpds, input, requireNoIncomingInitialTransitions);
    pre_comparison::requireSameResult(explicitResult, occurrences);
    std::optional<RA> candidates;
    if (thesisCandidates) {
        candidates = reconstructThesisExperiment2Candidates(rpds, input);
        pre_comparison::requireSameResult(explicitResult, *candidates);
    }

    const Parser parser;
    std::filesystem::create_directories(directory);
    parser.saveRA(explicitResult, directory / "explicit.ra.txt");
    parser.saveRA(bddResult, directory / "bdd.ra.txt");
    parser.saveRA(occurrences, directory / "explicit-with-duplicates.ra.txt");
    if (candidates) {
        parser.saveRA(*candidates, directory / "explicit-thesis-candidates.ra.txt");
        return candidates->delta.size();
    }
    return 0;
}
