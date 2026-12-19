#pragma once

#include "domain_limits.h"
#include "round_mode.h"
#include <cstddef>

namespace roundDisplay
{
struct StandbyView
{
  const char *deviceName;
  const char *stageName;
  unsigned long lastTimeMs;
  int penaltyCount;
  bool serverConnected;
  int targetCount;
  RoundMode roundMode;
  int prepDelaySec;
  unsigned long appliedPenaltyTimeMs;
};

struct OutboxStatus
{
  size_t pending;
  size_t capacity;
};

void showStandby(const StandbyView& view, const OutboxStatus& outbox);
void showBlockedStandby(const OutboxStatus& outbox, bool storageError);
void showConfirmationFailure(unsigned long timeMs, bool storageError);
void showFinished(unsigned long timeMs, int penaltyCount, const bool (&hitMask)[MAX_TARGETS], int targetCount, unsigned long appliedPenaltyTimeMs);
void showSplit(int index, int totalHits, int target, unsigned long splitMs, unsigned long previousSplitMs, int penaltyCount);
void showReaction(unsigned long timeMs, int target);
void showPreparation(int secondsLeft);
void showFalseStart();
void showGo();
void showRunning(unsigned long timeMs, float progress, const bool (&hitMask)[MAX_TARGETS], int targetCount);
void showDiscardWarning();
void tickScreensaver(unsigned long now, const char *deviceName, bool serverConnected);
void exitScreensaver();
}
