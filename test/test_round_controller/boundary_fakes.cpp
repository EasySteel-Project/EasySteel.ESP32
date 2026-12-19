#include "domain_limits.h"
#include "display.h"
#include <cstring>
#include "network.h"
#include "offline_buffer.h"
#include "result_outbox.cpp"
#include "mock_globals.cpp"
bool displayInit() { return true; }
void displayUpdate(const char *line1, const char *line2) {}
void displayUpdateBigTime(const char *label, const char *numStr, const char *suffix, float progress, int penaltyCount) {}
int testStandbyRenderCount = 0;
int testStandbyPrepDelaySec = -1;
char testStandbyOutboxStatus[24] = {};
size_t testOutboxCount = 0;
int testScreensaverTickCount = 0;
int testScreensaverExitCount = 0;
bool testProvisioning = false;
void displayUpdateStandby(const char *deviceName, const char *stageName, unsigned long lastTimeMs, int penaltyCount, bool serverConnected, int targetCount, RoundMode roundMode, const char *outboxStatus, int prepDelaySec, unsigned long appliedPenaltyTimeMs)
{
  testStandbyRenderCount++;
  testStandbyPrepDelaySec = prepDelaySec;
  strncpy(testStandbyOutboxStatus, outboxStatus ? outboxStatus : "", sizeof(testStandbyOutboxStatus) - 1);
}
void displayUpdateRunning(const char *timeStr, float progress, const bool hitMask[5], int targetCount) {}
char testFinishedTime[16] = {};
unsigned long testFinishedPenaltyTimeMs = 0;
bool testFinishedHitMask[MAX_TARGETS] = {};
void displayUpdateFinished(const char *timeStr, int penaltyCount, const bool hitMask[5], int targetCount, const char *footer, unsigned long appliedPenaltyTimeMs)
{
  testFinishedPenaltyTimeMs = appliedPenaltyTimeMs;
  strncpy(testFinishedTime, timeStr, sizeof(testFinishedTime) - 1);
  memcpy(testFinishedHitMask, hitMask, sizeof(testFinishedHitMask));
}
int testSplitIndex = 0;
int testSplitTarget = -1;
char testSplitTime[16] = {};
char testSplitDelta[16] = {};
void displayUpdateSplitDetail(int hitIndex, int totalHits, int targetId, const char *splitTimeStr, const char *deltaStr, int penaltyCount)
{
  testSplitIndex = hitIndex;
  testSplitTarget = targetId;
  strncpy(testSplitTime, splitTimeStr, sizeof(testSplitTime) - 1);
  strncpy(testSplitDelta, deltaStr, sizeof(testSplitDelta) - 1);
}
void displayUpdateReaction(const char *timeStr, int hitTarget) {}
void displayShowStartupAnimation() {}
int testMenuRenderCount = 0;
int testMenuSelectedIndex = -1;
char testMenuFirstItem[64] = {};
void displayUpdateMenuList(const char *headerTitle, const char *const *items, int itemCount, int selectedIndex, const char *footer)
{
  testMenuRenderCount++;
  testMenuSelectedIndex = selectedIndex;
  strncpy(testMenuFirstItem, itemCount > 0 ? items[0] : "", sizeof(testMenuFirstItem) - 1);
}
void displayUpdateValueEdit(const char *categoryTitle, const char *paramName, const char *valueStr, const char *hint, const char *footer) {}
char testConfirmationTitle[64] = {};
char testConfirmationLine1[64] = {};
char testConfirmationLine2[64] = {};
char testConfirmationFooter[64] = {};
void displayUpdateConfirmation(const char *title, const char *line1, const char *line2, const char *footer)
{
  strncpy(testConfirmationTitle, title ? title : "", sizeof(testConfirmationTitle) - 1);
  strncpy(testConfirmationLine1, line1 ? line1 : "", sizeof(testConfirmationLine1) - 1);
  strncpy(testConfirmationLine2, line2 ? line2 : "", sizeof(testConfirmationLine2) - 1);
  strncpy(testConfirmationFooter, footer ? footer : "", sizeof(testConfirmationFooter) - 1);
}
void displayUpdateSensorMatrix(const bool hitTargets[5], int lastHitIndex) {}
int testInfoRenderCount = 0;
unsigned long testInfoUptime = 0;
void displayUpdateDeviceInfo(const char *fwVersion, const char *deviceName, const char *ip, const char *mac, unsigned long uptimeSec)
{
  testInfoRenderCount++;
  testInfoUptime = uptimeSec;
}
void displayScreensaverTick(unsigned long currentMillis, const char *deviceName, bool isConnected) { testScreensaverTickCount++; }
void displayExitScreensaver() { testScreensaverExitCount++; }

bool testServerConnected = false;
bool testCommitAllowed = true;
bool testBufferCanAccept = true;
int testCommitCount = 0;
int testCommitAttemptCount = 0;
int testResetEventCount = 0;
int testRoundEventCount = 0;
unsigned long testRawTime = 0;
unsigned long testFinalTime = 0;
int testMissCount = 0;
int testPenaltyCount = 0;
bool networkIsProvisioning() { return testProvisioning; }
bool testWiFiConnected = true;
bool networkIsWiFiConnected() { return testWiFiConnected; }
bool networkIsServerConnected() { return testServerConnected; }
void networkSendEvent(const char* event, int, unsigned long) {
  if (strcmp(event, "start") == 0 || strcmp(event, "start_pressed") == 0 || strcmp(event, "hit") == 0) { testRoundEventCount++; }
  if (strcmp(event, "reset") == 0) { testResetEventCount++; }
}
BufferedRunData testCommittedRun = {};
bool offlineBufferPush(const char* id, const char* context, unsigned long raw, unsigned long time,
                       int misses, int penalties, int targets, const ResultHit* hits, int count)
{
  snprintf(testCommittedRun.runId, sizeof(testCommittedRun.runId), "%s", id);
  snprintf(testCommittedRun.contextId, sizeof(testCommittedRun.contextId), "%s", context);
  testCommittedRun.targetCount = targets;
  testCommittedRun.hitCount = count;
  for (int i = 0; i < count; ++i)
  {
    testCommittedRun.hits[i] = hits[i];
  }
  testCommitAttemptCount++;
  if (!testCommitAllowed || !testBufferCanAccept) { return false; }
  testCommitCount++; testRawTime = raw; testFinalTime = time; testMissCount = misses; testPenaltyCount = penalties;
  return true;
}
static String testName("Test");
const String& networkGetDeviceName() { return testName; }
const String& networkGetDeviceID() { return testName; }
const String& networkGetDevicePassword() { return testName; }
const String& networkGetServerIP() { return testName; }
String networkGetSSID() { return "Test"; }
String networkGetLocalIP() { return "127.0.0.1"; }
uint16_t networkGetTCPPort() { return 53421; }
bool networkReconnectWiFi(Button*) { return false; }
void networkStartAPMode() { testProvisioning = true; }
void networkStartWPS() {}
void networkResetCredentials() {}
void networkStopProvisioningAndSetManual() { testProvisioning = false; }
bool webServerMaintenanceActive() { return false; }
void webServerPublishState() {}
bool offlineBufferCanAccept() { return testBufferCanAccept; }
bool offlineBufferHasStorageError() { return !testCommitAllowed; }
size_t offlineBufferGetCount() { return testOutboxCount; }
bool networkClearOutbox() { return testCommitAllowed; }
