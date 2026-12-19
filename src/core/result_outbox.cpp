#include "result_outbox.h"
#include "domain_limits.h"
#include "offline_buffer.h"
#include <esp_system.h>
#include <cstdio>

static_assert(MAX_RECORDED_HITS <= TCP_MAX_RESULT_HITS, "Outbox must hold every recorded hit");

void resultOutboxGenerateRunId(char* runId, std::size_t capacity)
{
  snprintf(runId, capacity, "%08lx%08lx%08lx%08lx",
    static_cast<unsigned long>(esp_random()),
    static_cast<unsigned long>(esp_random()),
    static_cast<unsigned long>(esp_random()),
    static_cast<unsigned long>(esp_random()));
}

bool resultOutboxCommit(const RoundResult& result, const char* contextId,
                        int targetCount, const HitRecord* recordedHits, int hitCount, const char* roundId)
{
  if (hitCount < 0 || hitCount > MAX_RECORDED_HITS || (hitCount > 0 && !recordedHits))
  {
    return false;
  }

  ResultHit hits[TCP_MAX_RESULT_HITS] = {};
  for (int index = 0; index < hitCount; index++)
  {
    hits[index] = {recordedHits[index].targetId, recordedHits[index].splitTime};
  }
  char runId[TCP_RUN_ID_BYTES] = {};
  if (!roundId)
  {
    resultOutboxGenerateRunId(runId, sizeof(runId));
    roundId = runId;
  }
  return offlineBufferPush(roundId, contextId, result.rawTimeMs, result.timeMs,
                           result.missCount, result.penaltyCount, targetCount, hits, hitCount);
}
