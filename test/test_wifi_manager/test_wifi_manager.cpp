#include "hw_pins.h"
#include "network_defaults.h"
#include <unity.h>
#include "mock_globals.cpp"
#include "button.cpp"
#include "i18n.cpp"
#include "wifi_manager.cpp"
#include "network.cpp"

static State roundState;
static bool maintenance;
static bool requestWps;
static bool tcpBlocked;
static bool saveAllowed;
static int stationStarts, portalStarts, tcpStarts, saves;

void watchdogFeed() {}
void displayUpdate(const char*, const char*) {}
State roundControllerGetState() { return roundState; }
bool roundControllerIsIdle() { return roundState == STANDBY; }
bool storageLoadDevicePassword(String& password, uint32_t (*)()) { password = "password"; return true; }
void storageLoadDevice(String&, String&, uint16_t&, const String&) {}
void storageClearDevice() {}
bool storageLoadWiFi(String& ssid, String& pass) { ssid = "Test"; pass = "password"; return true; }
bool storageSaveWiFi(const String&, const String&) { ++saves; return saveAllowed; }
void storageClearWiFi() {}
bool offlineBufferInit() { return true; }
void offlineBufferTick(bool) {}
void remoteControlInit() {}
void remoteControlSetPcConnected(bool) {}
void webServerInitSTA(String&, String&, uint16_t&, const String&) { ++stationStarts; }
void webServerInitAP(const String&, const String&) { ++portalStarts; }
void webServerStop() { requestWps = false; }
void webServerTick() {}
bool webServerMaintenanceActive() { return maintenance; }
bool webServerCheckAndClearWpsPending()
{
  const bool pending = requestWps;
  requestWps = false;
  return pending;
}
void tcpClientInit() { ++tcpStarts; }
void tcpClientDisconnect() {}
bool tcpClientIsConnected() { return false; }
void tcpClientTick(unsigned long, bool blocked, const String&, uint16_t, const String&, const String&)
{
  tcpBlocked = blocked;
}
void tcpClientSendEvent(const String&, const String&, bool, const char*, int, unsigned long) {}
bool tcpClientSendResult(bool, unsigned long, unsigned long, int, int, const char*) { return false; }

void setUp()
{
  WiFi = MockWiFi{};
  ESP.restarts = 0;
  g_mockMillis = 0;
  g_mockPinState = HIGH;
  roundState = STANDBY;
  maintenance = requestWps = false;
  tcpBlocked = true;
  saveAllowed = true;
  stationStarts = portalStarts = tcpStarts = saves = 0;
}

void tearDown() {}

static void tick(uint32_t elapsed)
{
  g_mockMillis += elapsed;
  networkTick(millis());
}

static void bootOnline()
{
  WiFi.beginResult = WL_CONNECTED;
  networkInit();
  WiFi.beginResult = WL_DISCONNECTED;
  TEST_ASSERT_FALSE(WiFi.autoReconnect);
}

static void loseLink()
{
  WiFi.disconnect();
  WiFi.event(ARDUINO_EVENT_WIFI_STA_DISCONNECTED, {{201}});
  tick(0);
}

void test_router_returns_after_boot_timeout()
{
  networkInit();
  TEST_ASSERT_EQUAL(WIFI_CONNECT_TIMEOUT_MS, millis());
  TEST_ASSERT_EQUAL(WIFI_STA, WiFi.radio);
  TEST_ASSERT_FALSE(networkIsProvisioning());
  TEST_ASSERT_EQUAL(0, portalStarts);
  tick(4999);
  TEST_ASSERT_EQUAL(0, WiFi.retries);
  tick(1);
  TEST_ASSERT_EQUAL(1, WiFi.retries);
  roundState = RUNNING;
  WiFi.link = WL_CONNECTED;
  tick(100);
  TEST_ASSERT_EQUAL(0, stationStarts);
  TEST_ASSERT_EQUAL(0, tcpStarts);
  TEST_ASSERT_TRUE(tcpBlocked);
  roundState = STANDBY;
  tick(1);
  tick(1);
  TEST_ASSERT_EQUAL(1, stationStarts);
  TEST_ASSERT_EQUAL(1, tcpStarts);
  TEST_ASSERT_FALSE(tcpBlocked);
}

void test_stale_connected_status_does_not_hide_disconnect()
{
  bootOnline();
  WiFi.staleConnected = true;
  WiFi.disconnect();
  WiFi.event(ARDUINO_EVENT_WIFI_STA_DISCONNECTED, {{2}});
  tick(0);
  TEST_ASSERT_EQUAL(WL_CONNECTED, WiFi.status());
  TEST_ASSERT_FALSE(networkIsWiFiConnected());
  TEST_ASSERT_TRUE(tcpBlocked);
  tick(5000);
  TEST_ASSERT_EQUAL(1, WiFi.retries);
  WiFi.link = WL_CONNECTED;
  tick(1);
  TEST_ASSERT_TRUE(networkIsWiFiConnected());
  TEST_ASSERT_FALSE(tcpBlocked);
}

void test_dhcp_survives_retry_interval_and_late_ip()
{
  bootOnline();
  loseLink();
  tick(5000);
  WiFi.link = WL_IDLE_STATUS;
  tick(1);
  tick(19999);
  TEST_ASSERT_EQUAL(1, WiFi.retries);
  TEST_ASSERT_EQUAL(0, WiFi.forcedRestarts);
  WiFi.link = WL_CONNECTED;
  tick(1);
  tick(30000);
  TEST_ASSERT_EQUAL(0, WiFi.forcedRestarts);
  TEST_ASSERT_EQUAL(1, stationStarts);
}

void test_ip_loss_restarts_only_when_idle_across_rollover()
{
  bootOnline();
  g_mockMillis = UINT32_MAX - 1000;
  WiFi.link = WL_IDLE_STATUS;
  tick(0);
  tick(19999);
  TEST_ASSERT_EQUAL(0, WiFi.forcedRestarts);
  roundState = RUNNING;
  tick(1);
  roundState = STANDBY;
  maintenance = true;
  tick(100);
  TEST_ASSERT_EQUAL(0, WiFi.forcedRestarts);
  maintenance = false;
  tick(1);
  TEST_ASSERT_EQUAL(1, WiFi.forcedRestarts);
}

void test_repeated_outages_wait_for_standby_and_throttle_retries()
{
  bootOnline();
  for (int i = 1; i <= 50; ++i)
  {
    roundState = RUNNING;
    loseLink();
    tick(15000);
    TEST_ASSERT_EQUAL(i - 1, WiFi.retries);
    roundState = STANDBY;
    tick(1);
    tick(4999);
    TEST_ASSERT_EQUAL(i, WiFi.retries);
    WiFi.link = WL_CONNECTED;
    tick(1);
  }
  TEST_ASSERT_EQUAL(1, tcpStarts);
  TEST_ASSERT_EQUAL(0, WiFi.forcedRestarts);
}

void test_stop_disables_retries_at_boot_and_on_managed_station()
{
  Button stop(BTN_STOP_PIN);
  g_mockPinState = LOW;
  stop.init();
  networkInit(&stop);
  tick(60000);
  TEST_ASSERT_EQUAL(WIFI_OFF, WiFi.radio);
  TEST_ASSERT_EQUAL(0, WiFi.retries);
  WiFi.beginResult = WL_CONNECTED;
  TEST_ASSERT_TRUE(networkReconnectWiFi());
  loseLink();
  WiFi.beginResult = WL_DISCONNECTED;
  TEST_ASSERT_FALSE(networkReconnectWiFi(&stop));
  loseLink();
  tick(60000);
  TEST_ASSERT_EQUAL(WIFI_OFF, WiFi.radio);
  TEST_ASSERT_EQUAL(0, WiFi.retries);
}

void test_wps_without_ip_returns_to_setup_across_rollover()
{
  bootOnline();
  networkStartWPS();
  TEST_ASSERT_TRUE(networkIsProvisioning());
  g_mockMillis = UINT32_MAX - 1000;
  WiFi.event(ARDUINO_EVENT_WPS_ER_SUCCESS, {});
  tick(0);
  WiFi.link = WL_IDLE_STATUS;
  tick(19999);
  TEST_ASSERT_EQUAL(0, portalStarts);
  tick(1);
  TEST_ASSERT_EQUAL(1, portalStarts);
  TEST_ASSERT_EQUAL(WIFI_AP_STA, WiFi.radio);
  TEST_ASSERT_EQUAL(1, WiFi.wpsStops);
  TEST_ASSERT_EQUAL(0, saves);
  TEST_ASSERT_EQUAL(0, ESP.restarts);
}

void test_wps_cancel_ignores_late_events_and_pending_web_start()
{
  bootOnline();
  networkStartAPMode();
  requestWps = true;
  tick(0);
  networkStopProvisioningAndSetManual();
  networkStartAPMode();
  tick(1000);
  TEST_ASSERT_EQUAL(0, WiFi.wpsStarts);
  requestWps = true;
  tick(0);
  tick(500);
  TEST_ASSERT_EQUAL(1, WiFi.wpsStarts);
  networkStopProvisioningAndSetManual();
  WiFi.event(ARDUINO_EVENT_WPS_ER_TIMEOUT, {});
  WiFi.event(ARDUINO_EVENT_WPS_ER_SUCCESS, {});
  tick(150000);
  TEST_ASSERT_FALSE(networkIsProvisioning());
  TEST_ASSERT_EQUAL(WIFI_OFF, WiFi.radio);
  TEST_ASSERT_EQUAL(1, WiFi.wpsStops);
  TEST_ASSERT_EQUAL(2, portalStarts);
  TEST_ASSERT_EQUAL(0, saves);
}

void test_wps_missing_driver_event_and_cancel_during_ip_wait()
{
  bootOnline();
  networkStartWPS();
  tick(120000);
  TEST_ASSERT_EQUAL(1, portalStarts);
  networkStartWPS();
  WiFi.event(ARDUINO_EVENT_WPS_ER_SUCCESS, {});
  tick(1);
  networkStopProvisioningAndSetManual();
  tick(30000);
  TEST_ASSERT_FALSE(networkIsProvisioning());
  TEST_ASSERT_EQUAL(1, portalStarts);
  TEST_ASSERT_EQUAL(0, saves);
  TEST_ASSERT_EQUAL(2, WiFi.wpsStops);
}

void test_wps_storage_failure_returns_to_setup_without_restart()
{
  bootOnline();
  networkStartWPS();
  WiFi.event(ARDUINO_EVENT_WPS_ER_SUCCESS, {});
  tick(1);
  saveAllowed = false;
  WiFi.link = WL_CONNECTED;
  tick(1);
  TEST_ASSERT_EQUAL(1, saves);
  TEST_ASSERT_EQUAL(0, ESP.restarts);
  TEST_ASSERT_EQUAL(1, portalStarts);
  TEST_ASSERT_TRUE(networkIsProvisioning());
  TEST_ASSERT_EQUAL(WIFI_AP_STA, WiFi.radio);
}

void test_wps_saves_only_after_ip()
{
  bootOnline();
  networkStartWPS();
  WiFi.event(ARDUINO_EVENT_WPS_ER_SUCCESS, {});
  tick(1);
  WiFi.event(ARDUINO_EVENT_WPS_ER_TIMEOUT, {});
  tick(5000);
  TEST_ASSERT_EQUAL(0, saves);
  WiFi.link = WL_CONNECTED;
  tick(1);
  TEST_ASSERT_EQUAL(1, saves);
  TEST_ASSERT_EQUAL(1, ESP.restarts);
  TEST_ASSERT_EQUAL(0, portalStarts);
}

int main()
{
  UNITY_BEGIN();
  RUN_TEST(test_router_returns_after_boot_timeout);
  RUN_TEST(test_stale_connected_status_does_not_hide_disconnect);
  RUN_TEST(test_dhcp_survives_retry_interval_and_late_ip);
  RUN_TEST(test_ip_loss_restarts_only_when_idle_across_rollover);
  RUN_TEST(test_repeated_outages_wait_for_standby_and_throttle_retries);
  RUN_TEST(test_stop_disables_retries_at_boot_and_on_managed_station);
  RUN_TEST(test_wps_without_ip_returns_to_setup_across_rollover);
  RUN_TEST(test_wps_cancel_ignores_late_events_and_pending_web_start);
  RUN_TEST(test_wps_missing_driver_event_and_cancel_during_ip_wait);
  RUN_TEST(test_wps_saves_only_after_ip);
  RUN_TEST(test_wps_storage_failure_returns_to_setup_without_restart);
  return UNITY_END();
}
