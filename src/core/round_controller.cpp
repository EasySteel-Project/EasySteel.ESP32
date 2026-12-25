#include "hw_pins.h"
#include "domain_limits.h"
#include "round_controller.h"
#include "buzzer.h"
#include "button.h"
#include "round_display.h"
#include "round_gestures.h"
#include "standby_screensaver.h"
#include "leds.h"
#include "menu.h"
#include "network.h"
#include "storage.h"
#include "sensor_isr.h"
#include "round_result.h"
#include "result_outbox.h"
#include "scoring_rules.h"
#include "round_state.h"
#include "remote_control.h"
#include "training_result.h"
#include "offline_buffer.h"
#include <cstring>

static RoundSettings* settings = nullptr;
static Button* btnStart = nullptr;
static Button* btnStop = nullptr;
static Button* btnReset = nullptr;

// --- State Machine ---
static volatile State currentState = STANDBY;
static unsigned long delayEndTime = 0;
static unsigned long countdownId = 0;
static unsigned long falseStartStartedAt = 0;
static unsigned long randomDelayStartTime = 0;
static bool preparing = false;
static unsigned long lastPrepDispUpdate = 0;
static unsigned long lastPrepClickTime = 0;

// --- Input cooldown (prevents contact-bounce double-clicks) ---
static unsigned long inputCooldownUntil = 0;
static constexpr unsigned long INPUT_COOLDOWN_MS = 300;

static StandbyScreensaver screensaver;
static RoundGestures gestures;

// --- Timing and Scoring variables ---
static unsigned long startTime = 0;                         // Round start timestamp (after delay beep)
static unsigned long endTime = 0;                           // Current displayed time (including penalties)
static unsigned long baseEndTime = 0;                       // Raw time of the stop plate hit (no penalties)
static int penaltyCount = 0;                                // Number of +3.0s penalties added manually (max 10)
static int automaticMissCount = 0;                          // Misses calculated when the round finishes
static unsigned long lastRunningDispUpdate = 0;             // Running time display update timer
static int displayCycleIndex = 0;                           // Currently shown split item index (0=overall, >0=split hit)
static unsigned long lastRoundTimeMs = 0;                   // Last completed round time in ms
static unsigned long lastRoundPenaltyTimeMs = 0;
static int lastRoundPenaltyCount = 0;                       // Last completed round penalty count
static bool currentRoundIsSoloTraining = false;             // Captured when a round starts with a paired phone and no PC
static bool currentRoundIsMatch = false;                    // Latched when a round starts so mid-round reconnects cannot promote local runs
static bool confirmationFailed = false;
static char officialRunId[TCP_RUN_ID_BYTES] = {};
static char currentStageName[32] = "";                      // Current stage name
static char currentContextId[48] = "";                      // Opaque match context echoed with confirmed results
static bool matchSessionActive = false;                     // True when RangeControl is connected or match session is in progress

static HitRecord recordedHits[MAX_RECORDED_HITS];
static int recordedHitCount = 0;
static bool acceptedHits[MAX_TARGETS] = {};

// --- Shared Helpers ---

static void sendRoundEvent(const char *event, int target, unsigned long timeMs)
{
  if (roundModePublishesEvents(settings->mode))
  {
    networkSendEvent(event, target, timeMs);
  }
}

static bool isMatchSessionActive()
{
  if (roundModeUsesLocalResult(settings->mode, currentRoundIsSoloTraining))
  {
    return false;
  }
  return networkIsServerConnected() || (currentContextId[0] != '\0') || matchSessionActive ||
         offlineBufferGetCount() > 0 || offlineBufferHasStorageError();
}

static bool isMatchRound()
{
  if (currentState != STANDBY && currentState != MENU)
  {
    return currentRoundIsMatch;
  }
  return isMatchSessionActive();
}

bool roundControllerIsMatchActive()
{
  return isMatchRound();
}

void roundControllerClearMatchSession()
{
  matchSessionActive = false;
  currentContextId[0] = '\0';
  currentStageName[0] = '\0';
}

static void renderStandbyScreen()
{
  const bool matchActive = isMatchRound();
  const roundDisplay::OutboxStatus outbox{
    matchActive ? offlineBufferGetCount() : 0,
    OFFLINE_BUFFER_CAPACITY
  };
  if (matchActive && !offlineBufferCanAccept())
  {
    roundDisplay::showBlockedStandby(outbox, offlineBufferHasStorageError());
    return;
  }
  roundDisplay::showStandby({
    networkGetDeviceName().c_str(),
    currentStageName,
    lastRoundTimeMs,
    lastRoundPenaltyCount,
    networkIsServerConnected(),
    settings->targetCount,
    settings->mode,
    settings->preparationDelay,
    lastRoundPenaltyTimeMs
  }, outbox);
}


static void resetToStandby(bool keepDrill = false)
{
  roundResultDiscard();
  if (!keepDrill)
  {
    settings->mode = RoundMode::Competition;
  }
  sensorIsrDisable();
  currentState = STANDBY;
  ledsReset();
  sensorIsrReset();
  recordedHitCount = 0;
  memset(acceptedHits, 0, sizeof(acceptedHits));
  baseEndTime = 0;
  penaltyCount = 0;
  automaticMissCount = 0;
  displayCycleIndex = 0;
  gestures = RoundGestures{};
  currentRoundIsSoloTraining = false;
  currentRoundIsMatch = false;
  officialRunId[0] = '\0';
  confirmationFailed = false;
  randomDelayStartTime = 0;
  preparing = false;
  lastPrepDispUpdate = 0;
  lastPrepClickTime = 0;

  btnStart->wasPressed();
  btnStart->wasReleased();
  btnStop->wasPressed();
  btnStop->wasReleased();
  btnReset->wasPressed();
  btnReset->wasReleased();
  screensaver.wake(millis());

  if (!networkIsProvisioning())
  {
    renderStandbyScreen();
  }
  Serial.println("[ROUND] Reset to STANDBY");
}

static bool isStopPlateHitLast()
{
  if (recordedHitCount == 0)
    return false;
  return recordedHits[recordedHitCount - 1].targetId == 0;
}

static void updateFinishedDisplay()
{
  if (confirmationFailed)
  {
    roundDisplay::showConfirmationFailure(endTime, offlineBufferHasStorageError());
  }
  else if (settings->mode == RoundMode::ReactionDrill)
  {
    int target = recordedHitCount > 0 ? recordedHits[0].targetId : -1;
    roundDisplay::showReaction(endTime, target);
  }
  else if (displayCycleIndex == 0)
  {
    roundDisplay::showFinished(endTime, penaltyCount, acceptedHits, settings->targetCount, endTime - baseEndTime);
  }
  else if (displayCycleIndex <= recordedHitCount)
  {
    const HitRecord& hit = recordedHits[displayCycleIndex - 1];
    unsigned long previousSplit = displayCycleIndex == 1 ? 0 : recordedHits[displayCycleIndex - 2].splitTime;
    roundDisplay::showSplit(displayCycleIndex, recordedHitCount, hit.targetId, hit.splitTime, previousSplit, penaltyCount);
  }
}

static int calculateMissedTargets()
{
  return scoringRulesCalculateMissedTargets(settings->targetCount, acceptedHits, settings->mode);
}

static void updateResultScore()
{
  endTime = scoringRulesFinalTime(baseEndTime, penaltyCount);
  lastRoundTimeMs = endTime;
  lastRoundPenaltyCount = penaltyCount;
  lastRoundPenaltyTimeMs = endTime - baseEndTime;
  roundResultUpdate(baseEndTime, endTime, automaticMissCount, penaltyCount);
}

static void finishRound(unsigned long totalTimeMs, const char *reason, unsigned long currentMillis, int missedTargets)
{
  sensorIsrDisable();
  currentState = FINISHED;
  baseEndTime = totalTimeMs > ROUND_TIMEOUT_MS ? ROUND_TIMEOUT_MS : totalTimeMs;
  penaltyCount = missedTargets;
  automaticMissCount = missedTargets;
  updateResultScore();
  roundResultPrepare(baseEndTime, endTime, automaticMissCount, penaltyCount);
  if (currentRoundIsMatch)
  {
    resultOutboxGenerateRunId(officialRunId, sizeof(officialRunId));
  }

  bool trainingHitMask[MAX_TARGETS] = {};
  int trainingTargetIds[MAX_RECORDED_HITS] = {};
  unsigned long trainingSplitTimes[MAX_RECORDED_HITS] = {};
  for (int targetIndex = 0; targetIndex < MAX_TARGETS; targetIndex++)
  {
    trainingHitMask[targetIndex] = acceptedHits[targetIndex];
  }
  for (int hitIndex = 0; hitIndex < recordedHitCount; hitIndex++)
  {
    trainingTargetIds[hitIndex] = recordedHits[hitIndex].targetId;
    trainingSplitTimes[hitIndex] = recordedHits[hitIndex].splitTime;
  }
  if (currentRoundIsSoloTraining)
  {
    trainingResultPublish(
      static_cast<unsigned long>(esp_random()),
      baseEndTime,
      endTime,
      static_cast<int>(settings->mode),
      settings->targetCount,
      automaticMissCount,
      penaltyCount,
      trainingHitMask,
      trainingTargetIds,
      trainingSplitTimes,
      recordedHitCount,
      countdownId);
  }

  displayCycleIndex = 0;
  gestures = RoundGestures{};
  ledRedSet(false);
  buzzerPlay(BuzzerPattern::DoubleShort, currentMillis);

  btnStart->wasPressed();
  btnStart->wasReleased();
  btnStop->wasPressed();
  btnStop->wasReleased();
  btnReset->wasPressed();
  btnReset->wasReleased();

  updateFinishedDisplay();

  Serial.print("[ROUND] Round ended (");
  Serial.print(reason);
  Serial.print("): ");
  Serial.print(totalTimeMs);
  Serial.println(" ms");
}

static void startRound(unsigned long currentMillis)
{
  currentState = RUNNING;
  startTime = currentMillis;
  ledRedSet(true);
  // Keep the armed sensor queue intact across the start signal.
  recordedHitCount = 0;
  memset(acceptedHits, 0, sizeof(acceptedHits));
  baseEndTime = 0;
  penaltyCount = 0;
  automaticMissCount = 0;

  for (int i = 0; i < MAX_TARGETS; i++)
  {
    ledTargetSet(i, false);
  }

  buzzerPlay(BuzzerPattern::Start, currentMillis);
  lastRunningDispUpdate = currentMillis;
  roundDisplay::showGo();
  sendRoundEvent("start", -1, 0);
  Serial.println("[ROUND] Round started!");
}

// --- Hit Processing ---

static void processHits(unsigned long maximumSplitMs)
{
  const RoundMode mode = settings->mode;
  bool stopPlateHitThisPass = false;
  int i = -1;
  unsigned long hitTime = 0;

  while (sensorIsrPopNextHit(i, hitTime))
  {
    if (!scoringRulesShouldRecordTarget(i, settings->targetCount, mode))
      continue;

    unsigned long splitTime = hitTime - startTime;
    if (splitTime > maximumSplitMs)
    {
      break;
    }
    acceptedHits[i] = true;
    ledTargetSet(i, true);
    sendRoundEvent("hit", i, splitTime);

    if (recordedHitCount < MAX_RECORDED_HITS)
    {
      recordedHits[recordedHitCount] = { i, splitTime };
      recordedHitCount++;
    }

    if (i == 0)
    {
      stopPlateHitThisPass = true;
      buzzerPlay(BuzzerPattern::DoubleShort, hitTime);
      Serial.print("[HIT] STOP PLATE! Split Time: ");
    }
    else
    {
      if (!stopPlateHitThisPass)
      {
        buzzerPlay(BuzzerPattern::SingleShort, hitTime);
      }
      Serial.print("[HIT] Target ");
      Serial.print(i + 1);
      Serial.print("! Split Time: ");
    }
    Serial.print(splitTime);
    Serial.println(" ms");
    if (scoringRulesHitEndsRound(i, mode))
    {
      break;
    }
  }
}

static bool storeOfficialResult(const RoundResult& result)
{
  if (currentState != FINISHED || networkIsProvisioning())
  {
    return false;
  }
  if (!resultOutboxCommit(result, currentContextId, settings->targetCount, recordedHits, recordedHitCount, officialRunId))
  {
    Serial.println("[OUTBOX] Result not accepted; keep the pending result on the device");
    return false;
  }
  return true;
}

static bool submitFinishedResult()
{
  if (!isMatchRound())
  {
    roundResultDiscard();
    return true;
  }

  if (!roundResultConfirm(storeOfficialResult))
  {
    confirmationFailed = true;
    updateFinishedDisplay();
    return false;
  }
  return true;
}

// --- State Input Handlers ---

static void handleStandbyInput(unsigned long currentMillis, bool startPressed)
{
  const bool chord = btnStop->isDown() && btnReset->isDown() && !btnStart->isDown();
  if (gestures.menuRequested(currentMillis, chord))
  {
    currentState = MENU;
    menuEnter(currentMillis);
    inputCooldownUntil = currentMillis + INPUT_COOLDOWN_MS;
  }
  if (chord) { return; }

  if (startPressed && !btnStop->isDown() && !btnReset->isDown())
  {
    currentRoundIsSoloTraining = roundModeStartsPhoneTraining(
      settings->mode, remoteControlGetState() == RemoteControlState::Paired,
      remoteControlIsPcConnected());
    currentRoundIsMatch = isMatchSessionActive();
    if (currentRoundIsMatch && !offlineBufferCanAccept())
    {
      currentRoundIsSoloTraining = false;
      currentRoundIsMatch = false;
      renderStandbyScreen();
      return;
    }
    sendRoundEvent("start_pressed", -1, 0);
    unsigned long randomDelayMs = esp_random() % (START_DELAY_MAX_MS - START_DELAY_MIN_MS) + START_DELAY_MIN_MS;
    unsigned long prepDelayMs = static_cast<unsigned long>(settings->preparationDelay) * 1000UL;
    countdownId = roundStateNextCountdownId(countdownId);
    preparing = prepDelayMs != 0;
    randomDelayStartTime = currentMillis + prepDelayMs;
    delayEndTime = randomDelayStartTime + randomDelayMs;
    lastPrepDispUpdate = currentMillis;
    Serial.print("[BTN] Start pressed. Total delay: ");
    Serial.print(prepDelayMs + randomDelayMs);
    Serial.print(" ms (Prep: ");
    Serial.print(prepDelayMs);
    Serial.print(" ms, Random: ");
    Serial.print(randomDelayMs);
    Serial.println(" ms)...");

    ledRedSet(true);
    const int activeTargets = settings->mode == RoundMode::ReactionDrill ? MAX_TARGETS : settings->targetCount;
    sensorIsrReset(activeTargets, currentMillis, prepDelayMs);
    sensorIsrEnable(true);
    currentState = DELAY;
    if (settings->preparationDelay > 0)
    {
      lastPrepClickTime = currentMillis;
      buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
    }
    roundDisplay::showPreparation(settings->preparationDelay);
  }
}

// --- Public API ---


void roundControllerInit(HwButtons& buttons, RoundSettings& initialSettings)
{
  settings = &initialSettings;
  *settings = RoundSettings{};
  btnStart = &buttons.start;
  btnStop = &buttons.stop;
  btnReset = &buttons.reset;
  menuInit(buttons);
  trainingResultReset();

  buzzerInit();
  ledsInit();

  settings->targetCount = storageLoadTargetCount();

  settings->screensaverTimeout = storageLoadScreensaverTimeout();
  settings->setPreparationDelay(storageLoadPreparationDelay());

  int lang = storageLoadLanguage();
  settings->language = lang == 1 ? Language::EN : Language::DE;
  i18nSetLanguage(settings->language);

  for (int i = 0; i < MAX_TARGETS; i++)
  {
    pinMode(SENSOR_PINS[i], INPUT);
  }

  inputCooldownUntil = 0;
  lastRoundTimeMs = 0;
  lastRoundPenaltyCount = 0;
  lastRoundPenaltyTimeMs = 0;
  roundControllerClearMatchSession();
  resetToStandby();
}

int roundControllerGetScreensaverTimeout()
{
  return settings->screensaverTimeout;
}

void roundControllerSetScreensaverTimeout(int minutes)
{
  settings->screensaverTimeout = minutes;
}

int roundControllerGetTargetCount()
{
  return settings->targetCount;
}

bool roundControllerIsIdle()
{
  return currentState == STANDBY;
}

int roundControllerGetPendingOfficialRawTimeMs()
{
  return currentState == FINISHED && isMatchRound() ? static_cast<int>(baseEndTime) : -1;
}

const char* roundControllerGetPendingOfficialRunId()
{
  return roundControllerGetPendingOfficialRawTimeMs() >= 0 ? officialRunId : "";
}

const char *roundControllerGetStageName()
{
  return currentStageName;
}

const char *roundControllerGetContextId()
{
  return currentContextId;
}

void roundControllerSetMatchInfo(const char *contextId, const char *stage)
{
  if (!roundControllerIsIdle())
  {
    return;
  }
  if (contextId && stage && (contextId[0] != '\0' || stage[0] != '\0'))
  {
    snprintf(currentContextId, sizeof(currentContextId), "%s", contextId);
    snprintf(currentStageName, sizeof(currentStageName), "%s", stage);
    matchSessionActive = true;
    screensaver.wake(millis());
  }
  else
  {
    currentContextId[0] = '\0';
    currentStageName[0] = '\0';
  }
  if (currentState == STANDBY && !screensaver.isActive() && !networkIsProvisioning())
  {
    renderStandbyScreen();
  }
}

unsigned long roundControllerGetLastRoundTimeMs()
{
  return lastRoundTimeMs;
}

int roundControllerGetLastPenaltyCount()
{
  return lastRoundPenaltyCount;
}

void roundControllerTick(unsigned long currentMillis)
{
  if (currentState == MENU)
  {
    screensaver.noteActivity(currentMillis);
    if (!menuTick(currentMillis, *settings, roundControllerClearMatchSession))
    {
      resetToStandby(true);
    }
    return;
  }

  if (inputCooldownUntil != 0)
  {
    if (static_cast<long>(inputCooldownUntil - currentMillis) > 0)
    {
      // Discard the whole press instead of replaying it with a shorter duration.
      btnStart->consumeCurrentPress();
      btnStop->consumeCurrentPress();
      btnReset->consumeCurrentPress();
      return;
    }
    inputCooldownUntil = 0;
  }

  bool startPressed = btnStart->wasPressed();
  bool stopPressed = btnStop->wasPressed();
  bool resetPressed = btnReset->wasPressed();
  bool hardwareInputReceived = startPressed || stopPressed || resetPressed;
  bool remoteInputReceived = false;
  RemoteControlCommand remoteCommand = {RemoteControlAction::Start, 0};

  if (hardwareInputReceived)
  {
    remoteControlClearPendingCommand();
  }
  else
  {
    remoteInputReceived = remoteControlTakeCommand(remoteCommand, currentMillis, currentState, countdownId);
  }

  if (hardwareInputReceived || remoteInputReceived)
  {
    if (screensaver.wake(currentMillis))
    {
      renderStandbyScreen();
      if (hardwareInputReceived)
      {
        inputCooldownUntil = currentMillis + INPUT_COOLDOWN_MS;
        return;
      }
    }
  }

  if (remoteInputReceived)
  {
    if (remoteCommand.action == RemoteControlAction::SetMode)
    {
      roundControllerSetRoundMode(remoteCommand.value);
      inputCooldownUntil = currentMillis + INPUT_COOLDOWN_MS;
      return;
    }
    if (remoteCommand.action == RemoteControlAction::SetPrepDelay)
    {
      roundControllerSetPreparationDelay(remoteCommand.value);
      inputCooldownUntil = currentMillis + INPUT_COOLDOWN_MS;
      return;
    }
    if (remoteCommand.action == RemoteControlAction::Start)
    {
      if (currentState == STANDBY)
      {
        startPressed = true;
      }
      else if (currentState == FINISHED)
      {
        if (!roundModeUsesLocalResult(settings->mode, currentRoundIsSoloTraining)) { return; }
        resetToStandby(true);
        // A new countdown must accept physical Stop and Reset immediately.
        handleStandbyInput(currentMillis, true);
        return;
      }
      else
      {
        return;
      }
    }
    else if (remoteCommand.action == RemoteControlAction::Stop)
    {
      if (currentState != DELAY && currentState != RUNNING)
      {
        return;
      }
      stopPressed = true;
    }
    else if (remoteCommand.action == RemoteControlAction::Reset)
    {
      if (currentState == FINISHED)
      {
        if (!roundModeUsesLocalResult(settings->mode, currentRoundIsSoloTraining)) { return; }
        sendRoundEvent("reset", -1, 0);
        resetToStandby();
        inputCooldownUntil = currentMillis + INPUT_COOLDOWN_MS;
        return;
      }
      if (currentState != STANDBY && currentState != DELAY && currentState != RUNNING)
      {
        return;
      }
      resetPressed = true;
    }
  }

  if (resetPressed && roundStateAllowsImmediateReset(currentState))
  {
    sendRoundEvent("reset", -1, 0);
    resetToStandby();
    Serial.println("[BTN] Reset pressed during active round");
    inputCooldownUntil = currentMillis + INPUT_COOLDOWN_MS;
    return;
  }

  switch (currentState)
  {
  case STANDBY:
    if (networkIsProvisioning())
    {
      screensaver.noteActivity(currentMillis);
      break;
    }
    // Let the operator establish idle state before assigning a match context.
    // Do not clear the outbox, context or button state (including menu chords).
    if (resetPressed)
    {
      sendRoundEvent("reset", -1, 0);
      if (settings->mode == RoundMode::ReactionDrill)
      {
        resetToStandby();
      }
    }
    if (screensaver.tick(currentMillis, settings->screensaverTimeout,
          isMatchRound() && (offlineBufferGetCount() != 0 || offlineBufferHasStorageError()),
          networkGetDeviceName().c_str(), networkIsServerConnected()))
    {
      return;
    }

    handleStandbyInput(currentMillis, startPressed && !stopPressed && !resetPressed);

    {
      static unsigned long lastStandbyRefreshMs = 0;
      static bool lastServerState = false;
      bool currentServerState = networkIsServerConnected();
      if (currentServerState)
      {
        matchSessionActive = true;
      }
      else if (offlineBufferGetCount() == 0 && currentContextId[0] == '\0')
      {
        matchSessionActive = false;
      }
      if (currentState == STANDBY &&
          (currentServerState != lastServerState || currentMillis - lastStandbyRefreshMs >= 2000))
      {
        lastServerState = currentServerState;
        lastStandbyRefreshMs = currentMillis;
        renderStandbyScreen();
      }
    }
    break;

  case DELAY:
  {
    screensaver.noteActivity(currentMillis);
    ledRedBlink(currentMillis);

    // Abort countdown on Stop button (Red) or Reset button (Black)
    if (stopPressed || resetPressed)
    {
      sendRoundEvent("reset", -1, 0);
      resetToStandby();
      buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
      Serial.println("[DELAY] Countdown aborted by button press");
      inputCooldownUntil = currentMillis + INPUT_COOLDOWN_MS;
      return;
    }

    const uint32_t prepRemainingMs = roundControllerGetPrepDelayRemainingMs(currentMillis);
    if (prepRemainingMs > 0)
    {
      if (currentMillis - lastPrepClickTime >= PREP_DELAY_CLICK_INTERVAL_MS)
      {
        lastPrepClickTime = currentMillis;
        buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
      }

      if (currentMillis - lastPrepDispUpdate >= 250)
      {
        lastPrepDispUpdate = currentMillis;
        uint32_t prepSecsLeft = (prepRemainingMs + 999) / 1000;
        roundDisplay::showPreparation(static_cast<int>(prepSecsLeft));
      }
    }
    else
    {
      if (preparing)
      {
        preparing = false;
        roundDisplay::showPreparation(0);
      }

      // False start detection: early sensor hit before beep
      int falseStartTarget = -1;
      unsigned long falseStartTime = 0;
      if (sensorIsrPopNextHit(falseStartTarget, falseStartTime))
      {
        sensorIsrDisable();
        buzzerPlay(BuzzerPattern::DoubleShort, currentMillis);
        roundDisplay::showFalseStart();
        Serial.println("[ROUND] False start detected!");
        falseStartStartedAt = currentMillis;
        currentState = roundStateOnFalseStart(currentState);
        return;
      }
    }

    if (roundStateGetStartDelayRemainingMs(currentState, delayEndTime, currentMillis) == 0)
    {
      startRound(currentMillis);
    }
    break;
  }

  case FALSE_START:
    screensaver.noteActivity(currentMillis);
    if (roundStateAdvanceFalseStart(currentState, falseStartStartedAt, currentMillis) == STANDBY)
    {
      resetToStandby(true);
      inputCooldownUntil = currentMillis + INPUT_COOLDOWN_MS;
    }
    break;

  case RUNNING:
  {
    screensaver.noteActivity(currentMillis);
    const unsigned long elapsed = currentMillis - startTime;
    const bool manualStop = startPressed || stopPressed;
    const unsigned long maximumSplitMs = manualStop && elapsed < ROUND_TIMEOUT_MS
      ? elapsed : ROUND_TIMEOUT_MS;
    processHits(maximumSplitMs);

    if (sensorIsrTakeDroppedHitCount() > 0)
    {
      Serial.println("[ROUND] Sensor queue overflow; discarding invalid round");
      sendRoundEvent("reset", -1, 0);
      buzzerPlay(BuzzerPattern::DoubleShort, currentMillis);
      resetToStandby();
      return;
    }

    // A queued reaction hit has a more precise timestamp than the button poll.
    if (settings->mode == RoundMode::ReactionDrill && recordedHitCount > 0)
    {
      finishRound(recordedHits[0].splitTime, "Reaction Hit", currentMillis, 0);
      return;
    }

    if (isStopPlateHitLast())
    {
      // Zero is a valid split when the hit and start fall in the same millisecond.
      finishRound(recordedHits[recordedHitCount - 1].splitTime, "Stop Plate", currentMillis, calculateMissedTargets());
      if (startPressed || stopPressed) { inputCooldownUntil = currentMillis + INPUT_COOLDOWN_MS; }
      return;
    }

    if (manualStop)
    {
      finishRound(maximumSplitMs, startPressed ? "Green Button" : "Red Button", currentMillis, calculateMissedTargets());
      inputCooldownUntil = currentMillis + INPUT_COOLDOWN_MS;
      return;
    }

    if (elapsed >= ROUND_TIMEOUT_MS)
    {
      finishRound(ROUND_TIMEOUT_MS, "Timeout", currentMillis, calculateMissedTargets());
      return;
    }

    if (currentMillis - lastRunningDispUpdate >= 100)
    {
      lastRunningDispUpdate = currentMillis;
      float progress = (float)elapsed / (float)ROUND_TIMEOUT_MS;
      roundDisplay::showRunning(elapsed, progress, acceptedHits, settings->targetCount);
    }
    break;
  }

  case FINISHED:
  {
    screensaver.noteActivity(currentMillis);
    const bool review = roundModeAllowsResultReview(settings->mode);
    if (confirmationFailed && !offlineBufferHasStorageError() && offlineBufferCanAccept())
    {
      // Restore review without submitting the pending result or hiding a discard warning.
      confirmationFailed = false;
      if (!gestures.reset.pending()) { updateFinishedDisplay(); }
    }
    if (resetPressed || gestures.reset.pending() || confirmationFailed)
    {
      // Neither an interrupted hold nor its release belongs to the next review action.
      gestures.start = RoundPress{};
      gestures.stop = RoundPress{};
      btnStart->consumeCurrentPress();
      btnStop->consumeCurrentPress();
    }
    const PressAction reset = gestures.reset.update(currentMillis, resetPressed, btnReset->isDown(),
                                                    btnReset->wasReleased(), 1500, review);
    if (reset == PressAction::WarnDiscard)
    {
      roundDisplay::showDiscardWarning();
    }
    if (reset == PressAction::Long)
    {
      sendRoundEvent("reset", -1, 0);
      resetToStandby();
      buzzerPlay(BuzzerPattern::Confirm, currentMillis);
      Serial.println("[BTN] Reset button held (Long Press) - Round Reset");
      inputCooldownUntil = currentMillis + INPUT_COOLDOWN_MS;
      return;
    }
    if (reset == PressAction::CancelDiscard)
    {
      updateFinishedDisplay();
      return;
    }
    if (reset == PressAction::Short)
    {
      if (!submitFinishedResult())
      {
        inputCooldownUntil = currentMillis + INPUT_COOLDOWN_MS;
        return;
      }
      buzzerPlay(BuzzerPattern::Confirm, currentMillis);
      Serial.print("[BTN] Reset button short press - Round Scored: ");
      Serial.print(endTime);
      Serial.print(" ms, Total Penalties/Missed: ");
      Serial.println(penaltyCount);
      resetToStandby();
      inputCooldownUntil = currentMillis + INPUT_COOLDOWN_MS;
      return;
    }

    if (gestures.reset.pending())
    {
      return;
    }

    // An uncertain commit may already contain this physical confirmation.
    // Keep its fields unchanged until recovery; explicit long Reset still discards RAM.
    if (confirmationFailed)
    {
      if (startPressed || stopPressed) { updateFinishedDisplay(); }
      return;
    }

    if (startPressed && settings->mode == RoundMode::ReactionDrill)
    {
      resetToStandby(true);
      handleStandbyInput(currentMillis, true);
      return;
    }
    const PressAction start = gestures.start.update(currentMillis, startPressed, btnStart->isDown(),
                                                    btnStart->wasReleased(), 1000);
    if (start == PressAction::Long || start == PressAction::Short)
    {
      displayCycleIndex = start == PressAction::Long ? 0 : (displayCycleIndex + 1) % (recordedHitCount + 1);
      buzzerPlay(start == PressAction::Long ? BuzzerPattern::DoubleShort : BuzzerPattern::MenuClick, currentMillis);
      updateFinishedDisplay();
    }

    const PressAction stop = gestures.stop.update(currentMillis, stopPressed, btnStop->isDown(),
                                                  btnStop->wasReleased(), 1000);
    if (review && (stop == PressAction::Long || stop == PressAction::Short))
    {
      penaltyCount = stop == PressAction::Long || penaltyCount >= 10 || penaltyCount < automaticMissCount
        ? automaticMissCount : penaltyCount + 1;
      updateResultScore();
      if (currentRoundIsSoloTraining)
      {
        trainingResultUpdateScore(endTime, automaticMissCount, penaltyCount);
      }
      displayCycleIndex = 0;
      buzzerPlay(stop == PressAction::Long ? BuzzerPattern::DoubleShort : BuzzerPattern::MenuClick, currentMillis);
      updateFinishedDisplay();
    }
    // Keep pending results visible until physical confirmation or discard.
    break;
  }

  case MENU:
    break;
  }
}

State roundControllerGetState()
{
  return currentState;
}

int roundControllerGetRoundMode()
{
  return static_cast<int>(settings->mode);
}

bool roundControllerSetRoundMode(int mode)
{
  if (currentState != STANDBY || !roundModeIsSelectable(mode))
  {
    return false;
  }
  settings->mode = static_cast<RoundMode>(mode);
  screensaver.wake(millis());
  if (!networkIsProvisioning())
  {
    renderStandbyScreen();
  }
  return true;
}

unsigned long roundControllerGetElapsedMs(unsigned long currentMillis)
{
  if (currentState == RUNNING)
  {
    if (isStopPlateHitLast())
    {
      return recordedHits[recordedHitCount - 1].splitTime;
    }
    return static_cast<long>(currentMillis - startTime) >= 0 ? (currentMillis - startTime) : 0;
  }
  else if (currentState == FINISHED)
  {
    return endTime;
  }
  else if (currentState == STANDBY)
  {
    return lastRoundTimeMs;
  }
  return 0;
}

unsigned long roundControllerGetCountdownId()
{
  return countdownId;
}

unsigned long roundControllerGetStartDelayRemainingMs(unsigned long currentMillis)
{
  if (currentState != DELAY)
  {
    return 0;
  }

  return roundStateGetStartDelayRemainingMs(currentState, delayEndTime, currentMillis);
}

int roundControllerGetPreparationDelay()
{
  return settings->preparationDelay;
}

bool roundControllerSetPreparationDelay(int seconds)
{
  const int previous = settings->preparationDelay;
  if ((currentState != STANDBY && currentState != MENU) || !settings->setPreparationDelay(seconds))
  {
    return false;
  }
  if (!storageSavePreparationDelay(seconds))
  {
    settings->setPreparationDelay(previous);
    return false;
  }
  if (currentState == STANDBY && !screensaver.isActive() && !networkIsProvisioning())
  {
    renderStandbyScreen();
  }
  return true;
}

unsigned long roundControllerGetPrepDelayRemainingMs(unsigned long currentMillis)
{
  if (currentState != DELAY || !preparing)
  {
    return 0;
  }
  return roundStateGetPrepDelayRemainingMs(currentState, randomDelayStartTime, currentMillis);
}

unsigned long roundControllerGetAppliedPenaltyTimeMs()
{
  return currentState == FINISHED ? endTime - baseEndTime : 0;
}

int roundControllerGetPenaltyCount()
{
  return penaltyCount;
}

int roundControllerGetAutomaticMissCount()
{
  return automaticMissCount;
}

void roundControllerGetHitMask(bool* outMask, int maxTargets)
{
  if (!outMask)
  {
    return;
  }
  int limit = maxTargets < MAX_TARGETS ? maxTargets : MAX_TARGETS;
  for (int i = 0; i < limit; i++)
  {
    outMask[i] = acceptedHits[i];
  }
}

int roundControllerGetRecordedHits(int* outTargetIds, unsigned long* outSplitTimes, int maxHits)
{
  if (!outTargetIds || !outSplitTimes)
  {
    return 0;
  }
  int count = recordedHitCount < maxHits ? recordedHitCount : maxHits;
  for (int i = 0; i < count; i++)
  {
    outTargetIds[i] = recordedHits[i].targetId;
    outSplitTimes[i] = recordedHits[i].splitTime;
  }
  return count;
}

bool roundControllerGetLatestTrainingResult(TrainingResult &result)
{
  return trainingResultGet(result);
}
