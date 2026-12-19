#pragma once

#include "round_result.h"
#include <cstddef>

struct HitRecord
{
  int targetId;
  unsigned long splitTime;
};

void resultOutboxGenerateRunId(char* runId, std::size_t capacity);

/// Commit a physically confirmed result. The caller retains it on failure.
bool resultOutboxCommit(const RoundResult& result, const char* contextId,
                        int targetCount, const HitRecord* recordedHits, int hitCount, const char* roundId = nullptr);
