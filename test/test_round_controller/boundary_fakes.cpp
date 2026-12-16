#include "display.h"
#include <cstring>
#include "network.h"
#include "offline_buffer.h"
#include "mock_globals.cpp"
bool displayInit() { return true; }
void displayUpdate(const char *line1, const char *line2) {}
void displayUpdateBigTime(const char *label, const char *numStr, const char *suffix, float progress, int penaltyCount) {}
int testStandbyRenderCount = 0;
int testStandbyPrepDelaySec = -1;
int testScreensaverTickCount = 0;
int testScreensaverExitCount = 0;
bool testProvisioning = false;
void displayUpdateStandby(const char *deviceName, const char *stageName, unsigned long lastTimeMs, int penaltyCount, bool serverConnected, int targetCount, int roundMode, const char *outboxStatus, int prepDelaySec) { testStandbyRenderCount++; testStandbyPrepDelaySec = prepDelaySec; }
void displayUpdateRunning(const char *timeStr, float progress, const bool hitMask[5], int targetCount) {}
void displayUpdateFinished(const char *timeStr, int penaltyCount, const bool hitMask[5], int targetCount, const char *footer) {}
void displayUpdateSplitDetail(int hitIndex, int totalHits, int targetId, const char *splitTimeStr, const char *deltaStr, int penaltyCount) {}
void displayUpdateReaction(const char *timeStr, int hitTarget) {}
void displayShowStartupAnimation() {}
void displayUpdateMenuList(const char *headerTitle, const char *const *items, int itemCount, int selectedIndex, const char *footer) {}
void displayUpdateValueEdit(const char *categoryTitle, const char *paramName, const char *valueStr, const char *hint, const char *footer) {}
char testConfirmationTitle[64] = {};
void displayUpdateConfirmation(const char *title, const char *line1, const char *line2, const char *footer)
{
  strncpy(testConfirmationTitle, title ? title : "", sizeof(testConfirmationTitle) - 1);
}
void displayUpdateSensorMatrix(const bool hitTargets[5], int lastHitIndex) {}
void displayUpdateDeviceInfo(const char *fwVersion, const char *deviceName, const char *ip, const char *mac, unsigned long uptimeSec) {}
void displayScreensaverTick(unsigned long currentMillis, const char *deviceName, bool isConnected) { testScreensaverTickCount++; }
void displayExitScreensaver() { testScreensaverExitCount++; }

bool testServerConnected = false;
bool testCommitAllowed = true;
bool testBufferCanAccept = true;
int testCommitCount = 0;
int testResetEventCount = 0;
int testRoundEventCount = 0;
unsigned long testRawTime = 0;
unsigned long testFinalTime = 0;
int testMissCount = 0;
int testPenaltyCount = 0;
bool networkIsProvisioning() { return testProvisioning; }
bool networkIsWiFiConnected() { return true; }
bool networkIsServerConnected() { return testServerConnected; }
void networkSendEvent(const char* event, int, unsigned long) {
  if (strcmp(event, "start") == 0 || strcmp(event, "start_pressed") == 0 || strcmp(event, "hit") == 0) { testRoundEventCount++; }
  if (strcmp(event, "reset") == 0) { testResetEventCount++; }
}
bool networkSendResult(unsigned long raw, unsigned long time, int misses, int penalties, const char*)
{
  if (!testCommitAllowed) { return false; }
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
bool offlineBufferCanAccept() { return testBufferCanAccept; }
bool offlineBufferHasStorageError() { return !testCommitAllowed; }
size_t offlineBufferGetCount() { return 0; }
bool offlineBufferClear() { return testCommitAllowed; }
