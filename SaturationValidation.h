#pragma once

class RPDS;
class RA;

void validateInputs(const RPDS& rpds, const RA& input, bool requireNoIncomingInitialTransitions);
