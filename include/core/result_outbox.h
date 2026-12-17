#pragma once

#include "round_result.h"

struct HitRecord
{
  int targetId;
  unsigned long splitTime;
};

/// Commit a physically confirmed result. The caller retains it on failure.
bool resultOutboxCommit(const RoundResult& result, const char* contextId,
                        int targetCount, const HitRecord* recordedHits, int hitCount);
