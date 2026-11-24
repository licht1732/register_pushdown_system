#include "SaturationValidation.h"

#include "RA.h"
#include "RPDS.h"

#include <stdexcept>

void validateInputs(const RPDS& rpds, const RA& input, bool requireNoIncomingInitialTransitions) {
    rpds.validate();
    input.validate(requireNoIncomingInitialTransitions);
    if (rpds.k != input.k) {
        throw std::invalid_argument("RPDS and RA have different register counts");
    }
    if (input.initialStates != rpds.states) {
        throw std::invalid_argument("the RA initial states must equal the RPDS state set P");
    }
}
