#pragma once

#include "domain_limits.h"
#include "round_mode.h"

/// Return whether a sensor belongs to the active target set for the selected mode.
bool scoringRulesShouldRecordTarget(int targetIndex, int targetCount, RoundMode mode);

/// Return whether an accepted hit ends the round.
bool scoringRulesHitEndsRound(int targetIndex, RoundMode mode);

/// Count missing configured intermediate targets. Index 0 is always the stop plate.
/// Reaction Drill requires only one hit and has no missed intermediate targets.
int scoringRulesCalculateMissedTargets(int targetCount, const bool hitMask[MAX_TARGETS], RoundMode mode);

/// Calculate the capped result time, including three seconds per penalty.
unsigned long scoringRulesFinalTime(unsigned long rawTimeMs, int penaltyCount);
