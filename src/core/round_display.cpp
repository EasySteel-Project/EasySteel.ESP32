#include "domain_limits.h"
#include "round_display.h"
#include "display.h"
#include "ui_strings.h"
#include <cstdio>

namespace roundDisplay
{
static void formatOutbox(char (&text)[24], const OutboxStatus& outbox)
{
  snprintf(text, sizeof(text), STR_OUTBOX_PENDING_FORMAT,
    static_cast<unsigned int>(outbox.pending), static_cast<unsigned int>(outbox.capacity));
}

static void formatTime(char (&text)[16], unsigned long timeMs)
{
  snprintf(text, sizeof(text), STR_TIME_VALUE_FORMAT, timeMs / 1000, timeMs % 1000);
}

void showStandby(const StandbyView& view, const OutboxStatus& outbox)
{
  char pending[24] = {};
  if (outbox.pending > 0)
  {
    formatOutbox(pending, outbox);
  }
  displayUpdateStandby(view.deviceName, view.stageName, view.lastTimeMs, view.penaltyCount,
    view.serverConnected, view.targetCount, view.roundMode, pending[0] ? pending : nullptr,
    view.prepDelaySec, view.appliedPenaltyTimeMs);
}

void showBlockedStandby(const OutboxStatus& outbox, bool storageError)
{
  char pending[24];
  formatOutbox(pending, outbox);
  displayUpdateConfirmation(
    storageError ? STR_OUTBOX_STORAGE_ERROR : STR_OUTBOX_FULL,
    storageError ? STR_OUTBOX_SERVICE : pending,
    STR_OUTBOX_BLOCKED,
    storageError ? STR_OUTBOX_SERVICE : STR_OUTBOX_CONNECT);
}

void showConfirmationFailure(unsigned long timeMs, bool storageError)
{
  char time[24];
  snprintf(time, sizeof(time), STR_TIME_FORMAT, timeMs / 1000, timeMs % 1000);
  displayUpdateConfirmation(
    storageError ? STR_OUTBOX_STORAGE_ERROR : STR_OUTBOX_FULL,
    STR_OUTBOX_KEEP_RESULT,
    time,
    STR_OUTBOX_KEEP_POWER);
}

void showFinished(unsigned long timeMs, int penaltyCount, const bool (&hitMask)[MAX_TARGETS], int targetCount, unsigned long appliedPenaltyTimeMs)
{
  char time[16];
  formatTime(time, timeMs);
  displayUpdateFinished(time, penaltyCount, hitMask, targetCount, STR_FOOTER_FINISHED, appliedPenaltyTimeMs);
}

void showSplit(int index, int totalHits, int target, unsigned long splitMs, unsigned long previousSplitMs, int penaltyCount)
{
  char split[16];
  char delta[16];
  formatTime(split, splitMs);
  formatTime(delta, splitMs - previousSplitMs);
  displayUpdateSplitDetail(index, totalHits, target, split, delta, penaltyCount);
}

void showReaction(unsigned long timeMs, int target)
{
  char time[16];
  formatTime(time, timeMs);
  displayUpdateReaction(time, target);
}

void showPreparation(int secondsLeft)
{
  if (secondsLeft == 0)
  {
    displayUpdate(STR_PREPARE, STR_WAIT_FOR_BEEP);
    return;
  }
  char countdown[24];
  snprintf(countdown, sizeof(countdown), STR_PREP_COUNTDOWN_FORMAT, secondsLeft);
  displayUpdate(STR_PREPARE, countdown);
}

void showFalseStart()
{
  displayUpdate(STR_FALSE_START, STR_FALSE_START_HINT);
}

void showGo()
{
  displayUpdateBigTime(STR_GO, STR_INITIAL_TIME_VALUE, STR_UNIT_SECONDS);
}

void showRunning(unsigned long timeMs, float progress, const bool (&hitMask)[MAX_TARGETS], int targetCount)
{
  char time[16];
  snprintf(time, sizeof(time), STR_RUNNING_TIME_VALUE_FORMAT, timeMs / 1000, (timeMs % 1000) / 100);
  displayUpdateRunning(time, progress, hitMask, targetCount);
}

void showDiscardWarning()
{
  displayUpdateConfirmation(STR_DISCARD_TITLE, STR_DISCARD_HOLD, STR_DISCARD_CANCEL, "");
}

void tickScreensaver(unsigned long now, const char *deviceName, bool serverConnected)
{
  displayScreensaverTick(now, deviceName, serverConnected);
}

void exitScreensaver()
{
  displayExitScreensaver();
}
}
