#include "domain_limits.h"
#include <unity.h>
#include "round_controller.h"
#include "round_loop.h"
#include "buzzer.h"
#include "round_gestures.h"
#include "result_outbox.h"
#include <climits>
#include <cstring>
#include "round_result.h"
#include "storage.h"
#include "button.h"
#include "remote_control.h"
#include "offline_buffer.h"
#include "Preferences.h"

extern void onSensorHitIdx(int);
extern bool testServerConnected, testCommitAllowed, testBufferCanAccept, testProvisioning;
extern int testCommitCount, testMissCount, testPenaltyCount;
extern int testCommitAttemptCount;
extern int testResetEventCount, testRoundEventCount;
extern int testStandbyRenderCount, testStandbyPrepDelaySec, testScreensaverTickCount, testScreensaverExitCount;
extern int testBuzzerHighCount, testBuzzerPin;
extern int testMenuRenderCount;
extern char testMenuFirstItem[64];
extern bool testWiFiConnected;
extern int testMenuSelectedIndex, testInfoRenderCount;
extern unsigned long testInfoUptime;
extern unsigned long testRawTime, testFinalTime;
extern size_t testOutboxCount;
extern char testStandbyOutboxStatus[24], testFinishedTime[16], testSplitTime[16], testSplitDelta[16];
extern int testSplitIndex, testSplitTarget;
extern bool testFinishedHitMask[MAX_TARGETS];
extern unsigned long testFinishedPenaltyTimeMs;
extern char testConfirmationTitle[64], testConfirmationLine1[64], testConfirmationLine2[64], testConfirmationFooter[64];
static Button startButton(14), stopButton(12), resetButton(13);
static RoundSettings roundSettings;
static HwButtons buttons{startButton, stopButton, resetButton};

static void tick(unsigned long time)
{
  g_mockMillis = time;
  roundControllerTick(time);
}

static void edge(Button& button, bool down)
{
  g_mockPinState = down ? LOW : HIGH;
  button.update(g_mockMillis);
  g_mockMillis += 40;
  button.update(g_mockMillis);
  roundControllerTick(g_mockMillis);
}

static void click(Button& button)
{
  edge(button, true);
  edge(button, false);
}

void setUp()
{
  Preferences::resetAllStores();
  g_mockMillis = 10000;
  g_mockPinState = HIGH;
  startButton = Button(14); stopButton = Button(12); resetButton = Button(13);
  startButton.init(); stopButton.init(); resetButton.init();
  testServerConnected = true;
  testCommitAllowed = true;
  testBufferCanAccept = true;
  testProvisioning = false;
  testCommitCount = 0;
  testCommitAttemptCount = 0;
  testOutboxCount = 0;
  testResetEventCount = 0;
  testRoundEventCount = 0;
  testStandbyRenderCount = 0;
  testMenuRenderCount = 0;
  testMenuFirstItem[0] = '\0';
  testWiFiConnected = true;
  testMenuSelectedIndex = -1;
  testInfoRenderCount = 0;
  testInfoUptime = 0;
  testStandbyPrepDelaySec = -1;
  testScreensaverTickCount = 0;
  testScreensaverExitCount = 0;
  testBuzzerHighCount = 0;
  testConfirmationTitle[0] = '\0';
  testFinishedTime[0] = '\0';
  testSplitIndex = 0;
  remoteControlInit();
  roundControllerInit(buttons, roundSettings);
}
void tearDown() {}

static unsigned long startRun(int mode = 0)
{
  TEST_ASSERT_TRUE(roundControllerSetRoundMode(mode));
  click(startButton);
  TEST_ASSERT_EQUAL(DELAY, roundControllerGetState());
  tick(g_mockMillis + 5000);
  TEST_ASSERT_EQUAL(RUNNING, roundControllerGetState());
  return g_mockMillis;
}

static void hit(int target, unsigned long time)
{
  g_mockMillis = time;
  onSensorHitIdx(target);
}

void test_reset_during_manual_stop_cooldown_never_confirms()
{
  startRun();
  edge(stopButton, true);
  const unsigned long stopped = g_mockMillis;
  edge(stopButton, false);
  edge(resetButton, true);
  tick(stopped + 300);
  tick(stopped + 640);
  edge(resetButton, false);
  TEST_ASSERT_EQUAL(0, testCommitCount);
  TEST_ASSERT_TRUE(roundResultIsPending());
}

void test_stop_repress_during_cooldown_does_not_add_penalty()
{
  startRun();
  edge(stopButton, true);
  const unsigned long stopped = g_mockMillis;
  edge(stopButton, false);
  edge(stopButton, true);
  tick(stopped + 300);
  tick(stopped + 1500);
  edge(stopButton, false);
  TEST_ASSERT_EQUAL(roundControllerGetAutomaticMissCount(), roundControllerGetPenaltyCount());
}

void test_stop_during_discard_warning_cannot_leak_into_next_hold()
{
  const unsigned long began = startRun();
  hit(0, began + 1000); tick(began + 1000);
  edge(resetButton, true);
  click(stopButton);
  tick(g_mockMillis + 600);
  edge(resetButton, false);
  edge(stopButton, true);
  tick(g_mockMillis + 1100);
  edge(stopButton, false);
  TEST_ASSERT_EQUAL(roundControllerGetAutomaticMissCount(), roundControllerGetPenaltyCount());
}

void test_storage_recovery_restores_result_and_penalty_display()
{
  const unsigned long began = startRun();
  hit(0, began + 1000); tick(began + 1000);
  testCommitAllowed = false;
  click(resetButton);
  testFinishedTime[0] = 0;
  testCommitAllowed = true;
  tick(g_mockMillis + 500);
  TEST_ASSERT_TRUE(testFinishedTime[0] != 0);
  TEST_ASSERT_EQUAL(0, testCommitCount);
  TEST_ASSERT_TRUE(roundResultIsPending());
  click(stopButton);
  TEST_ASSERT_EQUAL(5, roundControllerGetPenaltyCount());
  char expected[16];
  snprintf(expected, sizeof(expected), i18n().timeValueFormat, 16UL, 0UL);
  TEST_ASSERT_EQUAL_STRING(expected, testFinishedTime);
}

void test_reaction_hit_precedes_manual_stop_in_same_tick()
{
  const unsigned long began = startRun(2);
  tick(began + 960);
  g_mockPinState = LOW;
  stopButton.update(g_mockMillis);
  hit(1, began + 995);
  stopButton.update(began + 1000);
  tick(began + 1000);
  TEST_ASSERT_EQUAL(995, roundControllerGetLastRoundTimeMs());
}

void test_reset_release_after_threshold_discards_without_intermediate_tick()
{
  const unsigned long began = startRun();
  hit(0, began + 1000); tick(began + 1000);
  edge(resetButton, true);
  const unsigned long pressed = g_mockMillis;
  tick(pressed + 600);
  tick(pressed + 1490);
  g_mockPinState = HIGH;
  resetButton.update(pressed + 1510);
  resetButton.update(pressed + 1550);
  tick(pressed + 1550);
  TEST_ASSERT_EQUAL(0, testCommitCount);
  TEST_ASSERT_EQUAL(STANDBY, roundControllerGetState());
}

void test_phone_restart_accepts_immediate_physical_stop()
{
  testServerConnected = false;
  TEST_ASSERT_TRUE(remoteControlBeginPairing(g_mockMillis));
  char token[REMOTE_SESSION_TOKEN_LENGTH + 1];
  TEST_ASSERT_EQUAL(RemotePairResult::Success,
    remoteControlPair(remoteControlGetPairingPin(), g_mockMillis, token, sizeof(token)));
  const unsigned long began = startRun();
  hit(0, began + 1000);
  tick(began + 1000);
  TEST_ASSERT_TRUE(remoteControlQueueCommand(RemoteControlAction::Start, 0,
    g_mockMillis, FINISHED, roundControllerGetCountdownId()));
  tick(g_mockMillis + 1);
  TEST_ASSERT_EQUAL(DELAY, roundControllerGetState());
  click(stopButton);
  TEST_ASSERT_EQUAL(STANDBY, roundControllerGetState());
  TEST_ASSERT_EQUAL(0, testCommitCount);
}

void test_start_during_confirmation_cooldown_is_not_replayed()
{
  const unsigned long began = startRun();
  hit(0, began + 1000); tick(began + 1000);
  click(resetButton);
  click(startButton);
  tick(g_mockMillis + 400);
  TEST_ASSERT_EQUAL(STANDBY, roundControllerGetState());
  click(startButton);
  TEST_ASSERT_EQUAL(DELAY, roundControllerGetState());
}

void test_prep_noise_cannot_mask_false_start_before_next_tick()
{
  TEST_ASSERT_TRUE(roundControllerSetPreparationDelay(1));
  const unsigned long at = g_mockMillis + 40;
  click(startButton);
  hit(1, at + 990);
  tick(at + 997);
  TEST_ASSERT_EQUAL(DELAY, roundControllerGetState());
  hit(1, at + 1001);
  tick(at + 1004);
  TEST_ASSERT_EQUAL(FALSE_START, roundControllerGetState());
}

void test_false_start_after_half_clock_range_with_and_without_prep()
{
  tick(0x90000000UL);
  for (int prep = 0; prep <= 1; ++prep)
  {
    TEST_ASSERT_TRUE(roundControllerSetRoundMode(0));
    TEST_ASSERT_TRUE(roundControllerSetPreparationDelay(prep));
    const unsigned long at = g_mockMillis + 40;
    click(startButton);
    if (prep) { tick(at + 1000); }
    hit(2, at + prep * 1000UL + 200);
    tick(g_mockMillis);
    TEST_ASSERT_EQUAL(FALSE_START, roundControllerGetState());
    tick(g_mockMillis + 1600);
    TEST_ASSERT_EQUAL(STANDBY, roundControllerGetState());
    tick(g_mockMillis + 400);
  }
}

void test_preparation_can_end_at_clock_zero()
{
  tick(ULONG_MAX - 1039UL);
  TEST_ASSERT_TRUE(roundControllerSetRoundMode(0));
  TEST_ASSERT_TRUE(roundControllerSetPreparationDelay(1));
  click(startButton);
  TEST_ASSERT_EQUAL(500, roundControllerGetPrepDelayRemainingMs(ULONG_MAX - 499UL));
  hit(1, ULONG_MAX - 10UL);
  tick(0);
  TEST_ASSERT_EQUAL(DELAY, roundControllerGetState());
  hit(1, 1);
  tick(2);
  TEST_ASSERT_EQUAL(FALSE_START, roundControllerGetState());
}

void test_inactive_target_cannot_suppress_stop_plate()
{
  roundSettings.targetCount = 3;
  const unsigned long began = startRun();
  hit(4, began + 700);
  hit(0, began + 720);
  tick(began + 725);
  TEST_ASSERT_EQUAL(FINISHED, roundControllerGetState());
  click(resetButton);
  TEST_ASSERT_EQUAL(720, testRawTime);
  TEST_ASSERT_EQUAL(2, testMissCount);
}

void test_drill_accepts_all_sensors_even_with_reduced_competition_targets()
{
  roundSettings.targetCount = 3;
  const unsigned long began = startRun(2);
  hit(4, began + 700);
  tick(began + 725);
  TEST_ASSERT_EQUAL(FINISHED, roundControllerGetState());
  TEST_ASSERT_EQUAL(700, roundControllerGetLastRoundTimeMs());
}

void test_stop_plate_at_start_timestamp_preserves_zero_split()
{
  const unsigned long began = startRun();
  hit(0, began);
  tick(began + 17);
  click(resetButton);
  TEST_ASSERT_EQUAL(1, testCommitCount);
  TEST_ASSERT_EQUAL(0, testRawTime);
  TEST_ASSERT_EQUAL(12000, testFinalTime);
}

void test_first_hit_after_rollover_has_no_phantom_debounce()
{
  tick(ULONG_MAX - 6000UL);
  const unsigned long began = startRun();
  hit(0, 0);
  tick(5);
  TEST_ASSERT_EQUAL(FINISHED, roundControllerGetState());
  click(resetButton);
  TEST_ASSERT_EQUAL(0UL - began, testRawTime);
}

void test_drill_abort_does_not_publish_competition_reset()
{
  startRun(2);
  click(resetButton);
  TEST_ASSERT_EQUAL(STANDBY, roundControllerGetState());
  TEST_ASSERT_EQUAL(0, testResetEventCount);
  tick(g_mockMillis + 400);
  TEST_ASSERT_TRUE(roundControllerSetRoundMode(2));
  click(startButton);
  click(stopButton);
  TEST_ASSERT_EQUAL(STANDBY, roundControllerGetState());
  TEST_ASSERT_EQUAL(0, testResetEventCount);
  tick(g_mockMillis + 400);
  startRun();
  click(resetButton);
  TEST_ASSERT_EQUAL(1, testResetEventCount);
}

void test_stop_or_reset_overrides_simultaneous_start()
{
  Button* cancelButtons[] = {&stopButton, &resetButton};
  for (Button* cancel : cancelButtons)
  {
    g_mockPinState = LOW;
    startButton.update(g_mockMillis);
    cancel->update(g_mockMillis);
    g_mockMillis += 40;
    startButton.update(g_mockMillis);
    cancel->update(g_mockMillis);
    tick(g_mockMillis);
    TEST_ASSERT_EQUAL(STANDBY, roundControllerGetState());
    edge(startButton, false);
    edge(*cancel, false);
  }
  TEST_ASSERT_EQUAL(0, testRoundEventCount);
  click(startButton);
  TEST_ASSERT_EQUAL(DELAY, roundControllerGetState());
}

void test_review_gestures_cross_clock_rollover_without_double_confirmation()
{
  RoundPress reset;
  const unsigned long start = ULONG_MAX - 100;
  TEST_ASSERT_EQUAL(PressAction::None, reset.update(start, true, true, false, 1500, true));
  TEST_ASSERT_EQUAL(PressAction::WarnDiscard, reset.update(start + 500, false, true, false, 1500, true));
  TEST_ASSERT_EQUAL(PressAction::None, reset.update(start + 501, false, true, false, 1500, true));
  TEST_ASSERT_EQUAL(PressAction::CancelDiscard, reset.update(start + 1499, false, false, true, 1500, true));
  TEST_ASSERT_FALSE(reset.pending());
  reset.update(2000, true, true, false, 1500, true);
  TEST_ASSERT_EQUAL(PressAction::Long, reset.update(3500, false, true, false, 1500, true));
  TEST_ASSERT_EQUAL(PressAction::None, reset.update(3550, false, false, true, 1500, true));
}

void test_standby_screensaver_respects_pending_delivery_and_consumes_wake_press()
{
  roundControllerSetScreensaverTimeout(1);
  testOutboxCount = 1;
  tick(g_mockMillis + 60000);
  TEST_ASSERT_EQUAL(0, testScreensaverTickCount);
  testOutboxCount = 0;
  tick(g_mockMillis + 1);
  TEST_ASSERT_EQUAL(1, testScreensaverTickCount);
  click(startButton);
  TEST_ASSERT_EQUAL(1, testScreensaverExitCount);
  TEST_ASSERT_EQUAL(STANDBY, roundControllerGetState());
  tick(g_mockMillis + 400);
  click(startButton);
  TEST_ASSERT_EQUAL(DELAY, roundControllerGetState());
}

void test_outbox_rejects_invalid_hit_bounds_before_persistence()
{
  const RoundResult result = {1000, 1000, 0, 0};
  const HitRecord hitRecord = {0, 1000};
  TEST_ASSERT_FALSE(resultOutboxCommit(result, "test", 1, nullptr, 1));
  TEST_ASSERT_FALSE(resultOutboxCommit(result, "test", 1, &hitRecord, MAX_RECORDED_HITS + 1));
  TEST_ASSERT_FALSE(resultOutboxCommit(result, "test", 1, &hitRecord, -1));
  TEST_ASSERT_EQUAL(0, testCommitAttemptCount);
}

void test_standby_renders_pending_outbox_and_blocking_alerts()
{
  TEST_ASSERT_GREATER_THAN(0, testStandbyRenderCount);
  TEST_ASSERT_EQUAL_STRING("", testStandbyOutboxStatus);

  testOutboxCount = 2;
  roundControllerSetMatchInfo("alice", "Roundabout");
  char pending[24];
  snprintf(pending, sizeof(pending), i18n().outboxPendingFormat, 2U,
    static_cast<unsigned int>(OFFLINE_BUFFER_CAPACITY));
  TEST_ASSERT_EQUAL_STRING(pending, testStandbyOutboxStatus);

  testBufferCanAccept = false;
  testOutboxCount = OFFLINE_BUFFER_CAPACITY;
  click(startButton);
  snprintf(pending, sizeof(pending), i18n().outboxPendingFormat,
    static_cast<unsigned int>(OFFLINE_BUFFER_CAPACITY), static_cast<unsigned int>(OFFLINE_BUFFER_CAPACITY));
  TEST_ASSERT_EQUAL_STRING(i18n().outboxFull, testConfirmationTitle);
  TEST_ASSERT_EQUAL_STRING(pending, testConfirmationLine1);
  TEST_ASSERT_EQUAL_STRING(i18n().outboxBlocked, testConfirmationLine2);
  TEST_ASSERT_EQUAL_STRING(i18n().outboxConnect, testConfirmationFooter);

  testCommitAllowed = false;
  click(startButton);
  TEST_ASSERT_EQUAL_STRING(i18n().outboxStorageError, testConfirmationTitle);
  TEST_ASSERT_EQUAL_STRING(i18n().outboxService, testConfirmationLine1);
  TEST_ASSERT_EQUAL_STRING(i18n().outboxService, testConfirmationFooter);
  TEST_ASSERT_EQUAL(STANDBY, roundControllerGetState());
  TEST_ASSERT_EQUAL(0, testRoundEventCount);
  TEST_ASSERT_EQUAL(0, testCommitAttemptCount);
}

void test_finished_redraw_keeps_official_result_pending()
{
  unsigned long began = startRun();
  hit(1, began + 300);
  hit(0, began + 800);
  tick(began + 800);
  char expected[24];
  snprintf(expected, sizeof(expected), i18n().timeValueFormat, 9UL, 800UL);
  TEST_ASSERT_EQUAL_STRING(expected, testFinishedTime);
  TEST_ASSERT_TRUE(testFinishedHitMask[0]);
  TEST_ASSERT_TRUE(testFinishedHitMask[1]);
  TEST_ASSERT_FALSE(testFinishedHitMask[2]);

  click(startButton);
  TEST_ASSERT_EQUAL(1, testSplitIndex);
  TEST_ASSERT_EQUAL(1, testSplitTarget);
  click(startButton);
  TEST_ASSERT_EQUAL(2, testSplitIndex);
  TEST_ASSERT_EQUAL(0, testSplitTarget);
  snprintf(expected, sizeof(expected), i18n().timeValueFormat, 0UL, 800UL);
  TEST_ASSERT_EQUAL_STRING(expected, testSplitTime);
  snprintf(expected, sizeof(expected), i18n().timeValueFormat, 0UL, 500UL);
  TEST_ASSERT_EQUAL_STRING(expected, testSplitDelta);
  TEST_ASSERT_EQUAL(FINISHED, roundControllerGetState());
  TEST_ASSERT_TRUE(roundResultIsPending());
  TEST_ASSERT_EQUAL(0, testCommitAttemptCount);

  testBufferCanAccept = false;
  click(resetButton);
  TEST_ASSERT_EQUAL_STRING(i18n().outboxFull, testConfirmationTitle);
  TEST_ASSERT_EQUAL_STRING(i18n().outboxKeepResult, testConfirmationLine1);
  snprintf(expected, sizeof(expected), i18n().timeFormat, 9UL, 800UL);
  TEST_ASSERT_EQUAL_STRING(expected, testConfirmationLine2);
  TEST_ASSERT_EQUAL_STRING(i18n().outboxKeepPower, testConfirmationFooter);
  tick(g_mockMillis + 400);
  testConfirmationTitle[0] = '\0';
  click(startButton);
  TEST_ASSERT_EQUAL_STRING(i18n().outboxFull, testConfirmationTitle);
  TEST_ASSERT_EQUAL(FINISHED, roundControllerGetState());
  TEST_ASSERT_TRUE(roundResultIsPending());
  TEST_ASSERT_EQUAL(1, testCommitAttemptCount);
}

extern BufferedRunData testCommittedRun;

void test_competition_freezes_first_stop_and_excludes_later_hits()
{
  roundControllerSetMatchInfo("series-1", "Roundabout");
  unsigned long began = startRun();
  hit(1, began + 500);
  hit(0, began + 1000);
  hit(2, began + 1030);
  hit(0, began + 1100);
  tick(began + 1200);
  TEST_ASSERT_EQUAL(FINISHED, roundControllerGetState());
  TEST_ASSERT_EQUAL(3, roundControllerGetAutomaticMissCount());
  TEST_ASSERT_EQUAL(10000, roundControllerGetElapsedMs(g_mockMillis));
  bool mask[MAX_TARGETS] = {};
  roundControllerGetHitMask(mask, MAX_TARGETS);
  TEST_ASSERT_FALSE(mask[2]);
  int targets[MAX_RECORDED_HITS]; unsigned long splits[MAX_RECORDED_HITS];
  TEST_ASSERT_EQUAL(2, roundControllerGetRecordedHits(targets, splits, MAX_RECORDED_HITS));
  TEST_ASSERT_EQUAL(0, testCommitAttemptCount);
  click(resetButton);
  TEST_ASSERT_EQUAL(32, std::strlen(testCommittedRun.runId));
  TEST_ASSERT_EQUAL_STRING("series-1", testCommittedRun.contextId);
  TEST_ASSERT_EQUAL(5, testCommittedRun.targetCount);
  TEST_ASSERT_EQUAL(2, testCommittedRun.hitCount);
  TEST_ASSERT_EQUAL(1, testCommittedRun.hits[0].target);
  TEST_ASSERT_EQUAL(500, testCommittedRun.hits[0].timeMs);
  TEST_ASSERT_EQUAL(0, testCommittedRun.hits[1].target);
  TEST_ASSERT_EQUAL(1000, testCommittedRun.hits[1].timeMs);
  TEST_ASSERT_EQUAL(1, testCommitCount);
  TEST_ASSERT_EQUAL(1000, testRawTime);
  TEST_ASSERT_EQUAL(3, testMissCount);
  TEST_ASSERT_EQUAL(STANDBY, roundControllerGetState());
}

void test_false_start_preserves_drill_until_manual_reset()
{
  roundControllerSetMatchInfo("alice", "Roundabout");
  TEST_ASSERT_TRUE(roundControllerSetRoundMode(2));
  click(startButton);
  hit(1, g_mockMillis + 100);
  tick(g_mockMillis);
  TEST_ASSERT_EQUAL(FALSE_START, roundControllerGetState());
  tick(g_mockMillis + 1500);
  TEST_ASSERT_EQUAL(STANDBY, roundControllerGetState());
  TEST_ASSERT_EQUAL(2, roundControllerGetRoundMode());
  TEST_ASSERT_EQUAL_STRING("alice", roundControllerGetContextId());
  tick(g_mockMillis + 400);
  click(startButton);
  tick(g_mockMillis + 5000);
  hit(3, g_mockMillis + 500);
  tick(g_mockMillis);
  TEST_ASSERT_EQUAL(FINISHED, roundControllerGetState());
  TEST_ASSERT_EQUAL(0, roundControllerGetAutomaticMissCount());
  TEST_ASSERT_EQUAL(0, testRoundEventCount);
  TEST_ASSERT_EQUAL(0, testCommitCount);
  click(resetButton);
  TEST_ASSERT_EQUAL(0, roundControllerGetRoundMode());
}

void test_reaction_drill_is_local_repeats_and_returns_to_competition()
{
  roundControllerSetMatchInfo("alice", "Roundabout");
  testCommitAllowed = false;
  testBufferCanAccept = false;
  unsigned long began = startRun(2);
  TEST_ASSERT_FALSE(roundControllerSetRoundMode(0));
  hit(3, began + 500); hit(0, began + 600); tick(began + 700);
  TEST_ASSERT_EQUAL(FINISHED, roundControllerGetState());
  TEST_ASSERT_EQUAL(500, roundControllerGetElapsedMs(g_mockMillis));
  TEST_ASSERT_EQUAL(0, testRoundEventCount);
  TEST_ASSERT_EQUAL(0, testCommitCount);
  click(startButton);
  TEST_ASSERT_EQUAL(DELAY, roundControllerGetState());
  TEST_ASSERT_EQUAL(2, roundControllerGetRoundMode());
  tick(g_mockMillis + 5000);
  hit(1, g_mockMillis + 500); tick(g_mockMillis);
  click(resetButton);
  TEST_ASSERT_EQUAL(STANDBY, roundControllerGetState());
  TEST_ASSERT_EQUAL(0, roundControllerGetRoundMode());
  TEST_ASSERT_EQUAL_STRING("alice", roundControllerGetContextId());
  TEST_ASSERT_EQUAL(0, testCommitCount);
  testCommitAllowed = true;
  testBufferCanAccept = true;
  tick(g_mockMillis + 400);
  began = startRun(); hit(0, began + 1000); tick(began + 1000);
  click(resetButton);
  TEST_ASSERT_EQUAL(1, testCommitCount);
}

void test_offline_drill_timeout_and_discard_never_submit()
{
  testServerConnected = false;
  roundControllerSetMatchInfo("alice", "Roundabout");
  unsigned long began = startRun(2);
  tick(began + 30000);
  TEST_ASSERT_EQUAL(FINISHED, roundControllerGetState());
  TEST_ASSERT_EQUAL(0, roundControllerGetAutomaticMissCount());
  click(resetButton);
  TEST_ASSERT_EQUAL(0, roundControllerGetRoundMode());
  TEST_ASSERT_EQUAL(0, testCommitCount);
  tick(g_mockMillis + 400);
  began = startRun(2); hit(4, began + 500); tick(began + 500);
  edge(resetButton, true); tick(g_mockMillis + 1600); edge(resetButton, false);
  TEST_ASSERT_EQUAL(STANDBY, roundControllerGetState());
  TEST_ASSERT_EQUAL(0, roundControllerGetRoundMode());
  TEST_ASSERT_EQUAL(0, testCommitCount);
}

void test_standalone_competition_after_boot_does_not_queue_results()
{
  testServerConnected = false;
  unsigned long began = startRun();
  hit(0, began + 1000); tick(began + 1000);
  click(resetButton);
  TEST_ASSERT_EQUAL(0, testCommitCount);
  TEST_ASSERT_FALSE(roundResultIsPending());
}

void test_menu_redraws_on_reentry_before_releasing_the_chord()
{
  for (int attempt = 1; attempt <= 2; ++attempt)
  {
    edge(stopButton, true);
    edge(resetButton, true);
    tick(g_mockMillis + MENU_HOLD_MS - 1);
    TEST_ASSERT_EQUAL(STANDBY, roundControllerGetState());
    tick(g_mockMillis + 1);
    TEST_ASSERT_EQUAL(MENU, roundControllerGetState());
    tick(g_mockMillis + 1);
    TEST_ASSERT_EQUAL(attempt, testMenuRenderCount);
    edge(stopButton, false);
    edge(resetButton, false);
    TEST_ASSERT_EQUAL(MENU, roundControllerGetState());
    TEST_ASSERT_EQUAL(attempt, testMenuRenderCount);

    edge(resetButton, true);
    tick(g_mockMillis + 1600);
    edge(resetButton, false);
    TEST_ASSERT_EQUAL(STANDBY, roundControllerGetState());
    tick(g_mockMillis + 1000);
  }
}

void test_drill_entry_is_first_menu_action_and_reset_exits_standby()
{
  TEST_ASSERT_FALSE(roundControllerSetRoundMode(1));
  edge(stopButton, true); edge(resetButton, true); tick(g_mockMillis + 1600);
  edge(stopButton, false); edge(resetButton, false);
  click(resetButton);
  TEST_ASSERT_EQUAL(STANDBY, roundControllerGetState());
  TEST_ASSERT_EQUAL(2, roundControllerGetRoundMode());
  tick(g_mockMillis + 400); click(resetButton);
  TEST_ASSERT_EQUAL(0, roundControllerGetRoundMode());
}

void test_paired_phone_can_exit_idle_drill_without_starting_a_round()
{
  testServerConnected = false;
  roundControllerSetMatchInfo("alice", "Roundabout");
  TEST_ASSERT_TRUE(remoteControlBeginPairing(g_mockMillis));
  char token[REMOTE_SESSION_TOKEN_LENGTH + 1];
  TEST_ASSERT_EQUAL(RemotePairResult::Success,
    remoteControlPair(remoteControlGetPairingPin(), g_mockMillis, token, sizeof(token)));
  TEST_ASSERT_TRUE(roundControllerSetRoundMode(2));
  TEST_ASSERT_TRUE(remoteControlQueueCommand(RemoteControlAction::Reset, 0,
    g_mockMillis, STANDBY, roundControllerGetCountdownId()));
  tick(g_mockMillis + 1);
  TEST_ASSERT_EQUAL(STANDBY, roundControllerGetState());
  TEST_ASSERT_EQUAL(0, roundControllerGetRoundMode());
  TEST_ASSERT_EQUAL_STRING("alice", roundControllerGetContextId());
  TEST_ASSERT_EQUAL(0, testCommitCount);
  TEST_ASSERT_FALSE(roundResultIsPending());
}

void test_unconfirmed_result_survives_inactivity_and_failed_commit()
{
  unsigned long began = startRun();
  hit(0, began + 1000); tick(began + 1000);
  tick(began + 20UL * 60000UL);
  TEST_ASSERT_EQUAL(FINISHED, roundControllerGetState());
  TEST_ASSERT_TRUE(roundResultIsPending());
  TEST_ASSERT_EQUAL(0, testCommitCount);
  testCommitAllowed = false;
  click(resetButton);
  TEST_ASSERT_EQUAL_STRING(i18n().outboxStorageError, testConfirmationTitle);
  TEST_ASSERT_EQUAL_STRING(i18n().outboxKeepResult, testConfirmationLine1);
  TEST_ASSERT_EQUAL_STRING(i18n().outboxKeepPower, testConfirmationFooter);
  TEST_ASSERT_TRUE(roundResultIsPending());
  TEST_ASSERT_EQUAL(1, testCommitAttemptCount);
  TEST_ASSERT_EQUAL(0, testCommitCount);
  testCommitAllowed = true;
  tick(g_mockMillis + 400);
  click(resetButton);
  TEST_ASSERT_EQUAL(2, testCommitAttemptCount);
  TEST_ASSERT_EQUAL(1, testCommitCount);
  TEST_ASSERT_EQUAL(1000, testRawTime);
  TEST_ASSERT_EQUAL(13000, testFinalTime);
  TEST_ASSERT_FALSE(roundResultIsPending());
}

void test_provisioning_exits_after_millis_rollover_below_boot_grace()
{
  RoundLoop loop;
  g_mockMillis = 0xFFFFFF00UL;
  loop.tick(g_mockMillis, buttons);

  // Wrap millis() into [0..BOOT_GRACE_PERIOD_MS] after ~49.7 days of uptime.
  g_mockMillis = 100UL;
  testProvisioning = true;
  loop.tick(g_mockMillis, buttons); // enters provisioning + starts 300 ms cooldown
  TEST_ASSERT_TRUE(testProvisioning);

  g_mockMillis = 450UL; // past 300 ms cooldown, still <= 1000 ms boot grace window
  loop.tick(g_mockMillis, buttons);

  g_mockPinState = LOW;
  stopButton.update(g_mockMillis);
  g_mockMillis += 40UL;
  stopButton.update(g_mockMillis);
  loop.tick(g_mockMillis, buttons);
  TEST_ASSERT_FALSE(testProvisioning);
  g_mockPinState = HIGH;
}

void test_provisioning_exit_discards_a_complete_start_press_during_cooldown()
{
  RoundLoop loop;
  testProvisioning = true;
  loop.setInitialProvisioning(true);
  auto edgeInLoop = [&](Button& button, bool down) {
    g_mockPinState = down ? LOW : HIGH;
    button.update(g_mockMillis);
    g_mockMillis += 40;
    button.update(g_mockMillis);
    loop.tick(g_mockMillis, buttons);
  };
  edgeInLoop(stopButton, true);
  TEST_ASSERT_FALSE(testProvisioning);
  edgeInLoop(stopButton, false);
  edgeInLoop(startButton, true);
  edgeInLoop(startButton, false);
  g_mockMillis += 400;
  loop.tick(g_mockMillis, buttons);
  TEST_ASSERT_EQUAL(STANDBY, roundControllerGetState());
  edgeInLoop(startButton, true);
  TEST_ASSERT_EQUAL(DELAY, roundControllerGetState());
}

void test_provisioning_advances_the_buzzer_across_the_input_cooldown()
{
  RoundLoop loop;
  testProvisioning = true;
  buzzerPlay(BuzzerPattern::Confirm, g_mockMillis);
  const unsigned long beginning = g_mockMillis;
  TEST_ASSERT_EQUAL(HIGH, testBuzzerPin);
  loop.tick(beginning, buttons);
  loop.tick(beginning + 50, buttons);
  TEST_ASSERT_EQUAL(LOW, testBuzzerPin);
  loop.tick(beginning + 100, buttons);
  TEST_ASSERT_EQUAL(HIGH, testBuzzerPin);
  loop.tick(beginning + 150, buttons);
  TEST_ASSERT_EQUAL(LOW, testBuzzerPin);
}

void test_manual_stop_excludes_hits_after_the_sampled_stop_time()
{
  const unsigned long started = startRun();
  hit(1, started + 1000);
  tick(started + 1000);
  tick(started + 4960);
  g_mockPinState = LOW;
  stopButton.update(g_mockMillis);
  stopButton.update(started + 5000);
  hit(2, started + 5001);
  roundControllerTick(started + 5000);
  TEST_ASSERT_EQUAL(FINISHED, roundControllerGetState());
  TEST_ASSERT_EQUAL(3, roundControllerGetAutomaticMissCount());
  TEST_ASSERT_EQUAL(5000, roundControllerGetPendingOfficialRawTimeMs());
  char runId[TCP_RUN_ID_BYTES];
  snprintf(runId, sizeof(runId), "%s", roundControllerGetPendingOfficialRunId());
  TEST_ASSERT_NOT_EQUAL(0, runId[0]);
  tick(started + 5400);
  edge(stopButton, false);
  click(resetButton);
  TEST_ASSERT_EQUAL(1, testCommitCount);
  TEST_ASSERT_EQUAL(5000, testRawTime);
  TEST_ASSERT_EQUAL_STRING(runId, testCommittedRun.runId);
  TEST_ASSERT_EQUAL(14000, testFinalTime);
  TEST_ASSERT_EQUAL(1, testCommittedRun.hitCount);
  TEST_ASSERT_EQUAL(1000, testCommittedRun.hits[0].timeMs);
}

void test_late_hits_cannot_create_unconfirmable_raw_time()
{
  unsigned long began = startRun();
  hit(0, began + 30010); tick(began + 30020);
  TEST_ASSERT_EQUAL(30000, roundControllerGetPendingOfficialRawTimeMs());
  click(resetButton);
  TEST_ASSERT_EQUAL(30000, testRawTime);
  TEST_ASSERT_EQUAL(30000, testFinalTime);
}

void test_display_receives_only_the_penalty_time_applied_before_the_cap()
{
  const unsigned long began = startRun();
  hit(1, began + 1000);
  hit(2, began + 2000);
  hit(3, began + 3000);
  hit(0, began + 29000);
  tick(began + 29000);
  TEST_ASSERT_EQUAL(1, roundControllerGetAutomaticMissCount());
  TEST_ASSERT_EQUAL(30000, roundControllerGetElapsedMs(g_mockMillis));
  TEST_ASSERT_EQUAL(1000, roundControllerGetAppliedPenaltyTimeMs());
  TEST_ASSERT_EQUAL(1000, testFinishedPenaltyTimeMs);
}

void test_training_penalty_correction_preserves_id_and_updates_score()
{
  testServerConnected = false;
  TEST_ASSERT_TRUE(remoteControlBeginPairing(g_mockMillis));
  char token[REMOTE_SESSION_TOKEN_LENGTH + 1];
  TEST_ASSERT_EQUAL(RemotePairResult::Success,
    remoteControlPair(remoteControlGetPairingPin(), g_mockMillis, token, sizeof(token)));
  unsigned long began = startRun();
  hit(0, began + 1000); tick(began + 1000);
  TrainingResult original, corrected;
  TEST_ASSERT_TRUE(roundControllerGetLatestTrainingResult(original));
  click(stopButton);
  TEST_ASSERT_TRUE(roundControllerGetLatestTrainingResult(corrected));
  TEST_ASSERT_EQUAL_STRING(original.id, corrected.id);
  TEST_ASSERT_EQUAL(16000, corrected.timeMs);
  TEST_ASSERT_EQUAL(5, corrected.penaltyCount);
  TEST_ASSERT_EQUAL(1000, corrected.rawTimeMs);
  TEST_ASSERT_EQUAL(1, corrected.hitCount);
  // Beginning the next attempt must not modify the previous published run.
  click(resetButton); tick(g_mockMillis + 400);
  startRun();
  TEST_ASSERT_TRUE(roundControllerGetLatestTrainingResult(corrected));
  TEST_ASSERT_EQUAL(16000, corrected.timeMs);
  const unsigned long secondStarted = g_mockMillis;
  hit(0, secondStarted + 2000);
  tick(secondStarted + 2000);
  TrainingResult retained[TRAINING_RESULT_HISTORY_CAPACITY];
  TEST_ASSERT_EQUAL(2, trainingResultCopyRecent(retained, TRAINING_RESULT_HISTORY_CAPACITY));
  TEST_ASSERT_EQUAL_STRING(original.id, retained[0].id);
  TEST_ASSERT_EQUAL(16000, retained[0].timeMs);
  TEST_ASSERT_EQUAL(2000, retained[1].rawTimeMs);
  TEST_ASSERT_EQUAL(14000, retained[1].timeMs);
}

void test_reaction_drill_preserves_phone_training_result_and_match_context()
{
  testServerConnected = false;
  TEST_ASSERT_TRUE(remoteControlBeginPairing(g_mockMillis));
  char token[REMOTE_SESSION_TOKEN_LENGTH + 1];
  TEST_ASSERT_EQUAL(RemotePairResult::Success,
    remoteControlPair(remoteControlGetPairingPin(), g_mockMillis, token, sizeof(token)));
  unsigned long began = startRun();
  hit(0, began + 1000); tick(began + 1000);
  TrainingResult training;
  TEST_ASSERT_TRUE(roundControllerGetLatestTrainingResult(training));
  click(resetButton);
  tick(g_mockMillis + 400);

  roundControllerSetMatchInfo("alice", "Roundabout");
  testOutboxCount = OFFLINE_BUFFER_CAPACITY;
  testBufferCanAccept = false;
  const int roundEventsBeforeDrill = testRoundEventCount;
  began = startRun(static_cast<int>(RoundMode::ReactionDrill));
  hit(MAX_TARGETS - 1, began + 500); tick(began + 500);
  TEST_ASSERT_EQUAL(FINISHED, roundControllerGetState());
  click(stopButton);
  TEST_ASSERT_EQUAL(0, roundControllerGetPenaltyCount());
  click(resetButton);

  TrainingResult latest;
  TEST_ASSERT_TRUE(roundControllerGetLatestTrainingResult(latest));
  TEST_ASSERT_EQUAL_STRING(training.id, latest.id);
  TEST_ASSERT_EQUAL(training.timeMs, latest.timeMs);
  TEST_ASSERT_EQUAL_STRING("alice", roundControllerGetContextId());
  TEST_ASSERT_EQUAL_STRING("Roundabout", roundControllerGetStageName());
  TEST_ASSERT_EQUAL(OFFLINE_BUFFER_CAPACITY, testOutboxCount);
  TEST_ASSERT_EQUAL(roundEventsBeforeDrill, testRoundEventCount);
  TEST_ASSERT_EQUAL(0, testCommitAttemptCount);
}

void test_settings_survive_boot_and_menu_exit_without_edits()
{
  storageSaveRoundMode(2);
  storageSaveScreensaverTimeout(15);
  storageSavePreparationDelay(10);
  roundControllerInit(buttons, roundSettings);
  TEST_ASSERT_EQUAL(0, roundControllerGetRoundMode());
  TEST_ASSERT_EQUAL(15, roundSettings.screensaverTimeout);
  TEST_ASSERT_EQUAL(10, roundControllerGetPreparationDelay());
  // Hold the real entry chord, then release it before exiting the main menu.
  edge(stopButton, true); edge(resetButton, true);
  tick(g_mockMillis + 1600);
  TEST_ASSERT_EQUAL(MENU, roundControllerGetState());
  edge(stopButton, false); edge(resetButton, false);
  edge(resetButton, true); tick(g_mockMillis + 1600); edge(resetButton, false);
  TEST_ASSERT_EQUAL(STANDBY, roundControllerGetState());
  TEST_ASSERT_EQUAL(2, storageLoadRoundMode());
  TEST_ASSERT_EQUAL(15, storageLoadScreensaverTimeout());
  roundControllerInit(buttons, roundSettings);
  TEST_ASSERT_EQUAL(0, roundControllerGetRoundMode());
  TEST_ASSERT_EQUAL(15, roundControllerGetScreensaverTimeout());
}

void test_physical_long_reset_discards_without_submission()
{
  unsigned long began = startRun();
  hit(0, began + 1000); tick(began + 1000);
  edge(resetButton, true); tick(g_mockMillis + 1600); edge(resetButton, false);
  TEST_ASSERT_EQUAL(STANDBY, roundControllerGetState());
  TEST_ASSERT_FALSE(roundResultIsPending());
  TEST_ASSERT_EQUAL(0, testCommitCount);
}

void test_competition_manual_stop_cannot_remove_automatic_misses()
{
  startRun();
  click(stopButton);
  tick(g_mockMillis + 400);
  edge(stopButton, true); tick(g_mockMillis + 1100); edge(stopButton, false);
  TEST_ASSERT_EQUAL(4, roundControllerGetPenaltyCount());
  click(resetButton);
  TEST_ASSERT_EQUAL(1, testCommitCount);
  TEST_ASSERT_EQUAL(4, testMissCount);
  TEST_ASSERT_EQUAL(4, testPenaltyCount);
}

void test_standby_reset_reports_idle_without_changing_context_or_submitting()
{
  roundControllerSetMatchInfo("training-context", "Roundabout");
  click(resetButton);
  TEST_ASSERT_EQUAL(STANDBY, roundControllerGetState());
  TEST_ASSERT_EQUAL(1, testResetEventCount);
  TEST_ASSERT_EQUAL_STRING("training-context", roundControllerGetContextId());
  TEST_ASSERT_EQUAL(0, testCommitCount);
}

void test_context_changes_only_in_standby_and_preserves_pending_result()
{
  roundControllerSetMatchInfo("alice", "Roundabout");
  click(startButton);
  roundControllerSetMatchInfo("bob", "Pendulum");
  TEST_ASSERT_EQUAL_STRING("alice", roundControllerGetContextId());
  tick(g_mockMillis + 5000);
  roundControllerSetMatchInfo("bob", "Pendulum");
  TEST_ASSERT_EQUAL_STRING("alice", roundControllerGetContextId());
  const unsigned long began = g_mockMillis;
  hit(0, began + 1000); tick(began + 1000);
  roundControllerSetMatchInfo("bob", "Pendulum");
  TEST_ASSERT_EQUAL(FINISHED, roundControllerGetState());
  TEST_ASSERT_TRUE(roundResultIsPending());
  TEST_ASSERT_EQUAL_STRING("alice", roundControllerGetContextId());
  TEST_ASSERT_EQUAL_STRING("Roundabout", roundControllerGetStageName());
  TEST_ASSERT_EQUAL(0, testCommitCount);
  click(resetButton);
  TEST_ASSERT_EQUAL(1, testCommitCount);
  roundControllerSetMatchInfo("bob", "Pendulum");
  TEST_ASSERT_EQUAL_STRING("bob", roundControllerGetContextId());
}

void test_releasing_discard_warning_keeps_result_and_allows_confirmation()
{
  unsigned long began = startRun();
  hit(0, began + 1000); tick(began + 1000);
  edge(resetButton, true);
  tick(g_mockMillis + 600);
  TEST_ASSERT_EQUAL_STRING(i18n().discardTitle, testConfirmationTitle);
  edge(resetButton, false);
  TEST_ASSERT_EQUAL(FINISHED, roundControllerGetState());
  TEST_ASSERT_TRUE(roundResultIsPending());
  TEST_ASSERT_EQUAL(0, testCommitCount);
  click(resetButton);
  TEST_ASSERT_EQUAL(1, testCommitCount);
  TEST_ASSERT_EQUAL(STANDBY, roundControllerGetState());
}

static void openMainMenuItem(int index)
{
  edge(stopButton, true); edge(resetButton, true);
  tick(g_mockMillis + 1600);
  edge(stopButton, false); edge(resetButton, false);
  for (int i = 0; i < index; ++i) { click(stopButton); }
  click(resetButton);
}

static void enterSettings()
{
  openMainMenuItem(1);
}

void test_password_short_reset_returns_to_same_network_item()
{
  openMainMenuItem(3);
  click(startButton);
  click(startButton);
  click(resetButton);
  TEST_ASSERT_EQUAL_STRING(i18nWeb().webPassword, testConfirmationTitle);
  const int renders = testMenuRenderCount;
  click(resetButton);
  TEST_ASSERT_EQUAL(renders + 1, testMenuRenderCount);
  TEST_ASSERT_EQUAL(11, testMenuSelectedIndex);
}

void test_pairing_timeout_consumes_reset_until_release()
{
  openMainMenuItem(2);
  TEST_ASSERT_EQUAL(RemoteControlState::Pairing, remoteControlGetState());
  const unsigned long deadline = g_mockMillis + REMOTE_PAIRING_TIMEOUT_MS;
  tick(deadline - 100);
  edge(resetButton, true);
  remoteControlTick(deadline);
  tick(deadline);
  edge(resetButton, false);
  TEST_ASSERT_EQUAL(RemoteControlState::Disabled, remoteControlGetState());
  TEST_ASSERT_EQUAL(2, testMenuSelectedIndex);
  click(resetButton);
  TEST_ASSERT_EQUAL(RemoteControlState::Pairing, remoteControlGetState());
}

void test_network_menu_refreshes_wifi_status_without_moving_selection()
{
  openMainMenuItem(3);
  TEST_ASSERT_NOT_NULL(strstr(testMenuFirstItem, i18n().statusConnected));
  click(stopButton);
  const int renders = testMenuRenderCount;
  const unsigned long nextSecond = (g_mockMillis / 1000UL + 1) * 1000UL;
  testWiFiConnected = false;
  tick(nextSecond - 1);
  TEST_ASSERT_EQUAL(renders, testMenuRenderCount);
  tick(nextSecond);
  TEST_ASSERT_NOT_NULL(strstr(testMenuFirstItem, i18n().statusDisconnected));
  TEST_ASSERT_EQUAL(1, testMenuSelectedIndex);
  testWiFiConnected = true;
  tick(nextSecond + 1000);
  TEST_ASSERT_NOT_NULL(strstr(testMenuFirstItem, i18n().statusConnected));
  TEST_ASSERT_EQUAL(renders + 2, testMenuRenderCount);
  TEST_ASSERT_EQUAL(1, testMenuSelectedIndex);
}

void test_info_refreshes_once_per_displayed_second_only_while_open()
{
  openMainMenuItem(6);
  const unsigned long seconds = g_mockMillis / 1000;
  TEST_ASSERT_EQUAL(seconds, testInfoUptime);
  tick((seconds + 1) * 1000 - 1);
  TEST_ASSERT_EQUAL(1, testInfoRenderCount);
  tick(g_mockMillis + 1);
  TEST_ASSERT_EQUAL(seconds + 1, testInfoUptime);
  click(resetButton);
  tick(g_mockMillis + 2000);
  TEST_ASSERT_EQUAL(2, testInfoRenderCount);
}

static void holdReset()
{
  edge(resetButton, true); tick(g_mockMillis + 1100); edge(resetButton, false);
}

void test_menu_cancel_restores_all_values_and_language_preview()
{
  enterSettings();
  for (int setting = 0; setting < 4; setting++)
  {
    const int targets = roundSettings.targetCount;
    const int delay = roundSettings.preparationDelay;
    const int timeout = roundSettings.screensaverTimeout;
    const Language language = roundSettings.language;
    click(resetButton);
    click(stopButton);
    holdReset();
    TEST_ASSERT_EQUAL(targets, roundSettings.targetCount);
    TEST_ASSERT_EQUAL(delay, roundSettings.preparationDelay);
    TEST_ASSERT_EQUAL(timeout, roundSettings.screensaverTimeout);
    TEST_ASSERT_EQUAL(language, roundSettings.language);
    TEST_ASSERT_EQUAL(language, i18nGetLanguage());
    click(stopButton);
  }
  holdReset(); holdReset();
  roundControllerInit(buttons, roundSettings);
  TEST_ASSERT_EQUAL(5, roundSettings.targetCount);
  TEST_ASSERT_EQUAL(0, roundSettings.preparationDelay);
  TEST_ASSERT_EQUAL(5, roundSettings.screensaverTimeout);
  TEST_ASSERT_EQUAL(Language::DE, roundSettings.language);
}

void test_corrupt_target_count_in_nvs_falls_back_to_max_targets()
{
  Preferences corrupt;
  corrupt.begin("easysteel");
  corrupt.putInt("targets", 0);
  corrupt.end();

  roundControllerInit(buttons, roundSettings);
  TEST_ASSERT_EQUAL(MAX_TARGETS, roundSettings.targetCount);
  TEST_ASSERT_EQUAL(MAX_TARGETS, roundControllerGetTargetCount());

  const unsigned long startTime = startRun(0);
  hit(0, startTime + 500);
  tick(startTime + 500);
  TEST_ASSERT_EQUAL(FINISHED, roundControllerGetState());
}

void test_target_count_save_failure_restores_value_and_shows_error()
{
  enterSettings();
  click(resetButton);
  click(stopButton);
  Preferences::failOpen = true;
  const int buzzerBefore = testBuzzerHighCount;
  click(resetButton);
  Preferences::failOpen = false;
  TEST_ASSERT_EQUAL(buzzerBefore, testBuzzerHighCount);
  TEST_ASSERT_EQUAL_STRING(i18n().outboxStorageError, testConfirmationTitle);
  TEST_ASSERT_EQUAL(5, roundSettings.targetCount);
  TEST_ASSERT_EQUAL(5, storageLoadTargetCount());
}

static void verify_settings_save_failure_restores_values(bool failOpen)
{
  enterSettings();
  click(stopButton);
  for (int setting = 1; setting <= 3; setting++)
  {
    click(resetButton);
    click(startButton);
    if (setting == 1) { TEST_ASSERT_EQUAL(1, roundSettings.preparationDelay); }
    if (setting == 2) { TEST_ASSERT_EQUAL(15, roundSettings.screensaverTimeout); }
    if (setting == 3) { TEST_ASSERT_EQUAL(Language::EN, i18nGetLanguage()); }

    Preferences::failOpen = failOpen;
    Preferences::failWrite = !failOpen;
    const int buzzerBefore = testBuzzerHighCount;
    click(resetButton);
    Preferences::failOpen = false;
    Preferences::failWrite = false;

    TEST_ASSERT_EQUAL(buzzerBefore, testBuzzerHighCount);
    TEST_ASSERT_EQUAL_STRING(i18n().outboxStorageError, testConfirmationTitle);
    TEST_ASSERT_EQUAL(0, roundSettings.preparationDelay);
    TEST_ASSERT_EQUAL(5, roundSettings.screensaverTimeout);
    TEST_ASSERT_EQUAL(Language::DE, roundSettings.language);
    TEST_ASSERT_EQUAL(Language::DE, i18nGetLanguage());
    TEST_ASSERT_EQUAL(0, storageLoadPreparationDelay());
    TEST_ASSERT_EQUAL(5, storageLoadScreensaverTimeout());
    TEST_ASSERT_EQUAL(static_cast<int>(Language::DE), storageLoadLanguage());

    click(resetButton);
    click(stopButton);
  }
}

void test_settings_save_open_failure_restores_values()
{
  verify_settings_save_failure_restores_values(true);
}

void test_settings_save_write_failure_restores_values()
{
  verify_settings_save_failure_restores_values(false);
}

void test_menu_apply_persists_and_later_cancel_keeps_applied_value()
{
  enterSettings();
  click(resetButton); click(stopButton); click(resetButton);
  TEST_ASSERT_EQUAL(4, storageLoadTargetCount());
  click(resetButton); click(stopButton); holdReset();
  TEST_ASSERT_EQUAL(4, roundSettings.targetCount);
  holdReset(); holdReset();
  roundControllerInit(buttons, roundSettings);
  TEST_ASSERT_EQUAL(4, roundSettings.targetCount);
}

void test_maintenance_clear_requires_selection_and_can_be_cancelled()
{
  roundControllerSetMatchInfo("alice", "Roundabout");
  edge(stopButton, true); edge(resetButton, true);
  tick(g_mockMillis + 1600);
  edge(stopButton, false); edge(resetButton, false);
  for (int item = 0; item < 5; item++)
  {
    click(stopButton);
  }
  click(resetButton);
  TEST_ASSERT_EQUAL_STRING(i18n().catMaintenance, testConfirmationTitle);
  click(resetButton);
  TEST_ASSERT_EQUAL_STRING(i18n().confirmClearOutboxTitle, testConfirmationTitle);
  click(stopButton);
  TEST_ASSERT_EQUAL_STRING("alice", roundControllerGetContextId());
  TEST_ASSERT_EQUAL_STRING(i18n().catMaintenance, testConfirmationTitle);
  click(resetButton);
  testCommitAllowed = false;
  click(startButton);
  TEST_ASSERT_EQUAL_STRING("alice", roundControllerGetContextId());
  TEST_ASSERT_EQUAL_STRING(i18n().outboxStorageError, testConfirmationTitle);
  testCommitAllowed = true;
  click(startButton);
  TEST_ASSERT_EQUAL_STRING("", roundControllerGetContextId());
  holdReset(); holdReset();
  TEST_ASSERT_EQUAL(STANDBY, roundControllerGetState());
}

void test_sensor_test_and_menu_exit_do_not_trigger_auto_standby()
{
  roundControllerSetScreensaverTimeout(2);
  edge(stopButton, true); edge(resetButton, true);
  tick(g_mockMillis + 1600);
  edge(stopButton, false); edge(resetButton, false);
  TEST_ASSERT_EQUAL(MENU, roundControllerGetState());

  // Navigate to 4. Hardware-Test -> 1. Sensor-Matrix
  for (int item = 0; item < 4; item++)
  {
    click(stopButton);
  }
  click(resetButton);
  click(resetButton);

  // Stay in Sensor-Matrix longer than the 2-minute Auto-Standby timeout
  for (int minute = 0; minute < 3; minute++)
  {
    tick(g_mockMillis + 60000UL);
  }
  TEST_ASSERT_EQUAL(MENU, roundControllerGetState());
  TEST_ASSERT_EQUAL(0, testScreensaverTickCount);

  // Exit Sensor-Matrix -> Test Menu -> Main Menu -> Standby
  holdReset();
  holdReset();
  holdReset();
  TEST_ASSERT_EQUAL(STANDBY, roundControllerGetState());

  // Next tick in Standby must NOT immediately jump into Auto-Standby
  tick(g_mockMillis + 1000UL);
  TEST_ASSERT_EQUAL(0, testScreensaverTickCount);

  // Only after a fresh 2-minute idle period in Standby should Auto-Standby activate
  tick(g_mockMillis + 120000UL);
  TEST_ASSERT_EQUAL(1, testScreensaverTickCount);
}

void test_ap_provisioning_from_menu_does_not_render_standby_or_screensaver()
{
  roundControllerSetScreensaverTimeout(2);
  edge(stopButton, true); edge(resetButton, true);
  tick(g_mockMillis + 1600);
  edge(stopButton, false); edge(resetButton, false);

  // Navigate to 3. Network -> item 8 (WLAN Setup (AP))
  for (int item = 0; item < 3; item++)
  {
    click(stopButton);
  }
  click(resetButton);
  for (int item = 0; item < 8; item++)
  {
    click(stopButton);
  }
  testStandbyRenderCount = 0;
  click(resetButton);

  TEST_ASSERT_TRUE(testProvisioning);
  TEST_ASSERT_EQUAL(0, testStandbyRenderCount);
  tick(g_mockMillis + 180000UL);
  TEST_ASSERT_EQUAL(0, testStandbyRenderCount);
  TEST_ASSERT_EQUAL(0, testScreensaverTickCount);
}

void test_start_does_not_overwrite_preparation_with_due_standby_refresh()
{
  TEST_ASSERT_TRUE(roundControllerSetPreparationDelay(1));
  tick(g_mockMillis);
  g_mockMillis += 2000;
  testStandbyRenderCount = 0;

  click(startButton);

  TEST_ASSERT_EQUAL(DELAY, roundControllerGetState());
  TEST_ASSERT_EQUAL(0, testStandbyRenderCount);
}

void test_prep_delay_shows_standby_badge_and_clicks_every_200ms()
{
  TEST_ASSERT_EQUAL(0, testStandbyPrepDelaySec);
  testStandbyRenderCount = 0;
  TEST_ASSERT_TRUE(roundControllerSetPreparationDelay(1));
  TEST_ASSERT_EQUAL(1, testStandbyRenderCount);
  TEST_ASSERT_EQUAL(1, testStandbyPrepDelaySec);

  testBuzzerHighCount = 0;
  unsigned long startAt = g_mockMillis + 40;
  click(startButton);
  TEST_ASSERT_EQUAL(DELAY, roundControllerGetState());
  // Initial click when preparation delay starts
  TEST_ASSERT_EQUAL(1, testBuzzerHighCount);

  // Before 200ms: no additional click
  tick(startAt + 199);
  TEST_ASSERT_EQUAL(1, testBuzzerHighCount);

  // At 200ms, 400ms, 600ms, 800ms: one click each during the 1000ms prep delay
  tick(startAt + 200);
  TEST_ASSERT_EQUAL(2, testBuzzerHighCount);
  tick(startAt + 400);
  TEST_ASSERT_EQUAL(3, testBuzzerHighCount);
  tick(startAt + 600);
  TEST_ASSERT_EQUAL(4, testBuzzerHighCount);
  tick(startAt + 800);
  TEST_ASSERT_EQUAL(5, testBuzzerHighCount);

  // Once the 1000ms prep delay finishes, random delay begins and clicking stops
  tick(startAt + 1000);
  TEST_ASSERT_EQUAL(DELAY, roundControllerGetState());
  TEST_ASSERT_EQUAL(0, roundControllerGetPrepDelayRemainingMs(g_mockMillis));
  TEST_ASSERT_EQUAL(5, testBuzzerHighCount);

  tick(startAt + 1200);
  tick(startAt + 1400);
  TEST_ASSERT_EQUAL(DELAY, roundControllerGetState());
  TEST_ASSERT_EQUAL(5, testBuzzerHighCount);
}

void test_bug040_offline_reboot_preserves_pending_outbox_visibility_and_blocks_start()
{
  // Full outbox after offline reboot: blocked standby, screensaver blocked, Start blocked
  testServerConnected = false;
  testOutboxCount = OFFLINE_BUFFER_CAPACITY;
  testBufferCanAccept = false;
  roundControllerInit(buttons, roundSettings);
  roundControllerSetScreensaverTimeout(1);

  TEST_ASSERT_TRUE(roundControllerIsMatchActive());
  TEST_ASSERT_EQUAL_STRING(i18n().outboxFull, testConfirmationTitle);
  tick(g_mockMillis + 60000);
  TEST_ASSERT_EQUAL(0, testScreensaverTickCount);
  click(startButton);
  TEST_ASSERT_EQUAL(STANDBY, roundControllerGetState());

  // Storage error with empty outbox after offline reboot: blocked standby, screensaver blocked, Start blocked
  testOutboxCount = 0;
  testCommitAllowed = false;
  testBufferCanAccept = false;
  testConfirmationTitle[0] = '\0';
  roundControllerInit(buttons, roundSettings);
  roundControllerSetScreensaverTimeout(1);

  TEST_ASSERT_TRUE(roundControllerIsMatchActive());
  TEST_ASSERT_EQUAL_STRING(i18n().outboxStorageError, testConfirmationTitle);
  tick(g_mockMillis + 60000);
  TEST_ASSERT_EQUAL(0, testScreensaverTickCount);
  click(startButton);
  TEST_ASSERT_EQUAL(STANDBY, roundControllerGetState());

  // Pending results with capacity after offline reboot: badge visible, screensaver blocked, confirmed run commits
  testOutboxCount = 2;
  testCommitAllowed = true;
  testBufferCanAccept = true;
  testStandbyOutboxStatus[0] = '\0';
  roundControllerInit(buttons, roundSettings);
  roundControllerSetScreensaverTimeout(1);

  TEST_ASSERT_TRUE(roundControllerIsMatchActive());
  char pending[24];
  snprintf(pending, sizeof(pending), i18n().outboxPendingFormat, 2U,
    static_cast<unsigned int>(OFFLINE_BUFFER_CAPACITY));
  TEST_ASSERT_EQUAL_STRING(pending, testStandbyOutboxStatus);
  tick(g_mockMillis + 60000);
  TEST_ASSERT_EQUAL(0, testScreensaverTickCount);

  unsigned long began = startRun();
  hit(0, began + 1000);
  tick(began + 1000);
  TEST_ASSERT_EQUAL(FINISHED, roundControllerGetState());
  click(resetButton);
  TEST_ASSERT_EQUAL(STANDBY, roundControllerGetState());
  TEST_ASSERT_EQUAL(1, testCommitCount);
}

void test_bug044_mid_round_reconnect_does_not_submit_offline_practice_run()
{
  testServerConnected = false;
  roundControllerInit(buttons, roundSettings);
  TEST_ASSERT_FALSE(roundControllerIsMatchActive());

  // Reconnect while RUNNING must not promote the offline practice run.
  unsigned long began = startRun();
  testServerConnected = true;
  hit(0, began + 1000);
  tick(began + 1000);
  TEST_ASSERT_EQUAL(FINISHED, roundControllerGetState());
  TEST_ASSERT_FALSE(roundControllerIsMatchActive());
  TEST_ASSERT_EQUAL(-1, roundControllerGetPendingOfficialRawTimeMs());
  TEST_ASSERT_EQUAL_STRING("", roundControllerGetPendingOfficialRunId());

  click(resetButton);
  TEST_ASSERT_EQUAL(STANDBY, roundControllerGetState());
  TEST_ASSERT_EQUAL(0, testCommitCount);

  // Back in STANDBY with server connected, the next round is an official match round.
  TEST_ASSERT_TRUE(roundControllerIsMatchActive());
  tick(g_mockMillis + 400);
  unsigned long officialBegan = startRun();
  testServerConnected = false;
  hit(0, officialBegan + 1000);
  tick(officialBegan + 1000);
  TEST_ASSERT_EQUAL(FINISHED, roundControllerGetState());
  TEST_ASSERT_TRUE(roundControllerIsMatchActive());
  TEST_ASSERT_EQUAL(1000, roundControllerGetPendingOfficialRawTimeMs());
  click(resetButton);
  TEST_ASSERT_EQUAL(STANDBY, roundControllerGetState());
  TEST_ASSERT_EQUAL(1, testCommitCount);
}

int main()
{
  UNITY_BEGIN();
  RUN_TEST(test_reset_during_manual_stop_cooldown_never_confirms);
  RUN_TEST(test_stop_repress_during_cooldown_does_not_add_penalty);
  RUN_TEST(test_stop_during_discard_warning_cannot_leak_into_next_hold);
  RUN_TEST(test_storage_recovery_restores_result_and_penalty_display);
  RUN_TEST(test_reaction_hit_precedes_manual_stop_in_same_tick);
  RUN_TEST(test_reset_release_after_threshold_discards_without_intermediate_tick);
  RUN_TEST(test_phone_restart_accepts_immediate_physical_stop);
  RUN_TEST(test_start_during_confirmation_cooldown_is_not_replayed);
  RUN_TEST(test_prep_noise_cannot_mask_false_start_before_next_tick);
  RUN_TEST(test_false_start_after_half_clock_range_with_and_without_prep);
  RUN_TEST(test_preparation_can_end_at_clock_zero);
  RUN_TEST(test_inactive_target_cannot_suppress_stop_plate);
  RUN_TEST(test_drill_accepts_all_sensors_even_with_reduced_competition_targets);
  RUN_TEST(test_stop_plate_at_start_timestamp_preserves_zero_split);
  RUN_TEST(test_first_hit_after_rollover_has_no_phantom_debounce);
  RUN_TEST(test_drill_abort_does_not_publish_competition_reset);
  RUN_TEST(test_stop_or_reset_overrides_simultaneous_start);
  RUN_TEST(test_review_gestures_cross_clock_rollover_without_double_confirmation);
  RUN_TEST(test_standby_screensaver_respects_pending_delivery_and_consumes_wake_press);
  RUN_TEST(test_outbox_rejects_invalid_hit_bounds_before_persistence);
  RUN_TEST(test_standby_renders_pending_outbox_and_blocking_alerts);
  RUN_TEST(test_finished_redraw_keeps_official_result_pending);
  RUN_TEST(test_start_does_not_overwrite_preparation_with_due_standby_refresh);
  RUN_TEST(test_prep_delay_shows_standby_badge_and_clicks_every_200ms);
  RUN_TEST(test_sensor_test_and_menu_exit_do_not_trigger_auto_standby);
  RUN_TEST(test_ap_provisioning_from_menu_does_not_render_standby_or_screensaver);
  RUN_TEST(test_maintenance_clear_requires_selection_and_can_be_cancelled);
  RUN_TEST(test_releasing_discard_warning_keeps_result_and_allows_confirmation);
  RUN_TEST(test_menu_cancel_restores_all_values_and_language_preview);
  RUN_TEST(test_corrupt_target_count_in_nvs_falls_back_to_max_targets);
  RUN_TEST(test_target_count_save_failure_restores_value_and_shows_error);
  RUN_TEST(test_settings_save_open_failure_restores_values);
  RUN_TEST(test_settings_save_write_failure_restores_values);
  RUN_TEST(test_menu_apply_persists_and_later_cancel_keeps_applied_value);
  RUN_TEST(test_context_changes_only_in_standby_and_preserves_pending_result);
  RUN_TEST(test_standby_reset_reports_idle_without_changing_context_or_submitting);
  RUN_TEST(test_physical_long_reset_discards_without_submission);
  RUN_TEST(test_competition_manual_stop_cannot_remove_automatic_misses);
  RUN_TEST(test_competition_freezes_first_stop_and_excludes_later_hits);
  RUN_TEST(test_false_start_preserves_drill_until_manual_reset);
  RUN_TEST(test_reaction_drill_is_local_repeats_and_returns_to_competition);
  RUN_TEST(test_password_short_reset_returns_to_same_network_item);
  RUN_TEST(test_pairing_timeout_consumes_reset_until_release);
  RUN_TEST(test_network_menu_refreshes_wifi_status_without_moving_selection);
  RUN_TEST(test_info_refreshes_once_per_displayed_second_only_while_open);
  RUN_TEST(test_menu_redraws_on_reentry_before_releasing_the_chord);
  RUN_TEST(test_drill_entry_is_first_menu_action_and_reset_exits_standby);
  RUN_TEST(test_paired_phone_can_exit_idle_drill_without_starting_a_round);
  RUN_TEST(test_offline_drill_timeout_and_discard_never_submit);
  RUN_TEST(test_standalone_competition_after_boot_does_not_queue_results);
  RUN_TEST(test_unconfirmed_result_survives_inactivity_and_failed_commit);
  RUN_TEST(test_provisioning_exits_after_millis_rollover_below_boot_grace);
  RUN_TEST(test_provisioning_exit_discards_a_complete_start_press_during_cooldown);
  RUN_TEST(test_provisioning_advances_the_buzzer_across_the_input_cooldown);
  RUN_TEST(test_manual_stop_excludes_hits_after_the_sampled_stop_time);
  RUN_TEST(test_late_hits_cannot_create_unconfirmable_raw_time);
  RUN_TEST(test_display_receives_only_the_penalty_time_applied_before_the_cap);
  RUN_TEST(test_training_penalty_correction_preserves_id_and_updates_score);
  RUN_TEST(test_reaction_drill_preserves_phone_training_result_and_match_context);
  RUN_TEST(test_settings_survive_boot_and_menu_exit_without_edits);
  RUN_TEST(test_bug040_offline_reboot_preserves_pending_outbox_visibility_and_blocks_start);
  RUN_TEST(test_bug044_mid_round_reconnect_does_not_submit_offline_practice_run);
  return UNITY_END();
}
