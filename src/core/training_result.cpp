#include "domain_limits.h"
#include "training_result.h"

#include <stdio.h>
#include <string.h>

static TrainingResult history[TRAINING_RESULT_HISTORY_CAPACITY] = {};
static std::size_t nextResult = 0;
static std::size_t resultCount = 0;
static unsigned long resultRevision = 0;

static std::size_t latestIndex()
{
  return (nextResult + TRAINING_RESULT_HISTORY_CAPACITY - 1) % TRAINING_RESULT_HISTORY_CAPACITY;
}

void trainingResultReset()
{
  nextResult = 0;
  resultCount = 0;
  resultRevision = 0;
}

void trainingResultPublish(
  unsigned long nonce,
  unsigned long rawTimeMs,
  unsigned long timeMs,
  int mode,
  int targetCount,
  int missCount,
  int penaltyCount,
  const bool *hitMask,
  const int *targetIds,
  const unsigned long *splitTimes,
  int hitCount,
  unsigned long countdownId)
{
  TrainingResult& latestResult = history[nextResult];
  latestResult = {};
  resultRevision++;
  snprintf(latestResult.id, sizeof(latestResult.id), "%08lx-%08lx", nonce, resultRevision);
  latestResult.countdownId = countdownId;
  latestResult.rawTimeMs = rawTimeMs;
  latestResult.timeMs = timeMs;
  latestResult.mode = mode;
  latestResult.targetCount = targetCount;
  latestResult.missCount = missCount;
  latestResult.penaltyCount = penaltyCount;

  for (int targetIndex = 0; targetIndex < MAX_TARGETS; targetIndex++)
  {
    latestResult.hitMask[targetIndex] = hitMask != nullptr && hitMask[targetIndex];
  }

  int boundedHitCount = hitCount;
  if (boundedHitCount < 0)
  {
    boundedHitCount = 0;
  }
  if (boundedHitCount > MAX_RECORDED_HITS)
  {
    boundedHitCount = MAX_RECORDED_HITS;
  }
  if (targetIds == nullptr || splitTimes == nullptr)
  {
    boundedHitCount = 0;
  }

  latestResult.hitCount = boundedHitCount;
  for (int hitIndex = 0; hitIndex < boundedHitCount; hitIndex++)
  {
    latestResult.hits[hitIndex] = {targetIds[hitIndex], splitTimes[hitIndex]};
  }

  nextResult = (nextResult + 1) % TRAINING_RESULT_HISTORY_CAPACITY;
  if (resultCount < TRAINING_RESULT_HISTORY_CAPACITY) { ++resultCount; }
}

bool trainingResultGet(TrainingResult &result)
{
  if (resultCount == 0) { return false; }
  result = history[latestIndex()];
  return true;
}

std::size_t trainingResultCopyRecent(TrainingResult* results, std::size_t capacity)
{
  const std::size_t copied = resultCount < capacity ? resultCount : capacity;
  const std::size_t start = (nextResult + TRAINING_RESULT_HISTORY_CAPACITY - copied) % TRAINING_RESULT_HISTORY_CAPACITY;
  for (std::size_t index = 0; index < copied; ++index)
  {
    results[index] = history[(start + index) % TRAINING_RESULT_HISTORY_CAPACITY];
  }
  return copied;
}

void trainingResultUpdateScore(unsigned long timeMs, int missCount, int penaltyCount)
{
  if (resultCount == 0) { return; }
  TrainingResult& latestResult = history[latestIndex()];
  latestResult.timeMs = timeMs;
  latestResult.missCount = missCount;
  latestResult.penaltyCount = penaltyCount;
}
