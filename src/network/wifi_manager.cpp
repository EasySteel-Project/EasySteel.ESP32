#include "network_defaults.h"
#include "wifi_manager.h"
#include "network.h"
#include "wps_start.h"
#include <atomic>
#include "wifi_reconnect_policy.h"
#include "device_identity.h"
#include "web_server.h"
#include "display.h"
#include "ui_strings.h"
#include "storage.h"
#include "button.h"
#include "watchdog.h"
#include "round_controller.h"

#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_system.h>
#include <esp_wps.h>
#include <DNSServer.h>

enum class WpsState { Off, Pairing, Credentials, AwaitIp, Failed, TimedOut };
static std::atomic<WpsState> wpsState{WpsState::Off};
static constexpr uint32_t WPS_PAIRING_TIMEOUT_MS = 120000;
static constexpr uint32_t IP_TIMEOUT_MS = 20000;
static uint32_t wpsStartedAt = 0;
static bool wpsScheduled = false;
static uint32_t wpsRequestTime = 0;
static esp_wps_config_t wpsConfig;
static DNSServer dnsServer;
static WifiReconnectPolicy staReconnectPolicy(5000);
static std::atomic<int> staDisconnectReason{-1};
static bool stationOnline = false;
static bool awaitingIp = false;
static uint32_t associatedAt = 0;

// Arduino clears the STA bits on every disconnect, even when status() stays
// WL_CONNECTED (for example after WIFI_REASON_AUTH_EXPIRE).
static bool stationHasIp()
{
  return (WiFi.getStatusBits() & STA_HAS_IP_BIT) != 0;
}

static void onWiFiEvent(WiFiEvent_t event, WiFiEventInfo_t info)
{
  WpsState expected = WpsState::Pairing;
  switch (event)
  {
  case ARDUINO_EVENT_WPS_ER_SUCCESS:
    wpsState.compare_exchange_strong(expected, WpsState::Credentials);
    break;
  case ARDUINO_EVENT_WPS_ER_FAILED:
    wpsState.compare_exchange_strong(expected, WpsState::Failed);
    break;
  case ARDUINO_EVENT_WPS_ER_TIMEOUT:
    wpsState.compare_exchange_strong(expected, WpsState::TimedOut);
    break;
  case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
    staDisconnectReason.store(info.wifi_sta_disconnected.reason);
    break;
  default:
    break;
  }
}

static void resetWifiSession()
{
  wpsScheduled = false;
  const WpsState previous = wpsState.exchange(WpsState::Off);
  if (previous != WpsState::Off && previous != WpsState::AwaitIp)
  {
    esp_wifi_wps_disable();
  }
  staReconnectPolicy.setManaged(false);
  staDisconnectReason.store(-1);
  stationOnline = false;
  awaitingIp = false;
}

bool wifiManagerInit(String& chipId, String& apPassword)
{
  // The loop owns scheduled retries. Arduino may still retry the first failure once.
  WiFi.setAutoReconnect(false);
  WiFi.onEvent(onWiFiEvent);
  // Enable the radio entropy source before generating a persistent device secret.
  WiFi.mode(WIFI_STA);
  uint8_t mac[6] = {};
  if (esp_read_mac(mac, ESP_MAC_WIFI_STA) != ESP_OK)
  {
    Serial.println("[WIFI] Cannot read device identity");
    return false;
  }
  char id[16];
  formatDeviceId(mac, id);
  chipId = id;
  return storageLoadDevicePassword(apPassword, esp_random);
}

void wifiManagerStartAP(const String& chipId, const String& apPassword)
{
  resetWifiSession();
  WiFi.disconnect();

  String apName = String(AP_SSID_PREFIX) + chipId.substring(chipId.length() - 4);

  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(apName.c_str(), apPassword.c_str());

  // Start Captive Portal DNS Server (redirect all domains to ESP32 IP)
  dnsServer.start(53, "*", WiFi.softAPIP());

  Serial.print("AP started: ");
  Serial.println(apName);
  Serial.print("IP: ");
  Serial.println(WiFi.softAPIP());

  char line2[32];
  snprintf(line2, sizeof(line2), "%s", apPassword.c_str());
  displayUpdate(WiFi.softAPIP().toString().c_str(), line2);
}

WifiConnectResult wifiManagerTryConnect(const String &ssid, const String &pass, const String &hostname, Button *abortBtn)
{
  resetWifiSession();
  dnsServer.stop();
  Serial.print("[WIFI] Connecting to: ");
  Serial.println(ssid);
  displayUpdate(STR_CONNECTING, abortBtn ? STR_WIFI_STOP_OFFLINE : ssid.c_str());

  WiFi.mode(WIFI_STA);
  if (hostname.length() > 0)
  {
    WiFi.setHostname(hostname.c_str());
  }

  WiFi.begin(ssid.c_str(), pass.c_str());

  unsigned long start = millis();
  while (!stationHasIp())
  {
    unsigned long now = millis();

    if (abortBtn)
    {
      abortBtn->update(now);
      if (abortBtn->wasPressed() || abortBtn->isDown())
      {
        Serial.println("[WIFI] Connection cancelled by user -> Offline mode");
        WiFi.disconnect();
        WiFi.mode(WIFI_OFF);
        return WifiConnectResult::Cancelled;
      }
    }

    if (now - start >= WIFI_CONNECT_TIMEOUT_MS)
    {
      Serial.println("[WIFI] Connection timeout; retrying in Standby");
      staReconnectPolicy.setManaged(true);
      staReconnectPolicy.onDisconnected(now);
      return WifiConnectResult::RetryPending;
    }
    watchdogFeed();
    delay(50);
  }

  Serial.printf("[WIFI] Connected! IP: %s RSSI: %d dBm\n",
    WiFi.localIP().toString().c_str(), WiFi.RSSI());
  WiFi.setSleep(false);
  staDisconnectReason.store(-1);
  stationOnline = true;
  staReconnectPolicy.setManaged(true);
  staReconnectPolicy.onConnected();
  return WifiConnectResult::Connected;
}


void wifiManagerStartWPS()
{
  if (wpsState.load() != WpsState::Off) { return; }
  resetWifiSession();

  Serial.println("Starting WPS...");
  displayUpdate(STR_WPS_ACTIVE, STR_PRESS_ROUTER_WPS);

  webServerStop();
  dnsServer.stop();
  WiFi.disconnect();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);

  wpsConfig.wps_type = WPS_TYPE_PBC;
  strcpy(wpsConfig.factory_info.manufacturer, "ESPRESSIF");
  strcpy(wpsConfig.factory_info.model_number, "ESP32");
  strcpy(wpsConfig.factory_info.model_name, "ESPRESSIF IOT");
  strcpy(wpsConfig.factory_info.device_name, "ESP STATION");

  wpsStartedAt = millis();
  wpsState.store(WpsState::Pairing);
  startWpsOrRecover([] { return esp_wifi_wps_enable(&wpsConfig) == ESP_OK; },
    [] { return esp_wifi_wps_start(0) == ESP_OK; }, [] {
      networkStartAPMode();
      displayUpdate(STR_WPS_FAILED, STR_WLAN_ERROR);
    });
}

static void tickWps(WpsState state, uint32_t now)
{
  if (state == WpsState::Credentials)
  {
    wpsState.store(WpsState::AwaitIp);
    esp_wifi_wps_disable();
    wpsStartedAt = now;
    displayUpdate(STR_WPS_OK, STR_CONNECTING);
    if (WiFi.begin() != WL_CONNECT_FAILED) { return; }
    state = WpsState::Failed;
  }

  if (state == WpsState::AwaitIp && stationHasIp())
  {
    wpsState.store(WpsState::Off);
    if (!storageSaveWiFi(WiFi.SSID(), WiFi.psk()))
    {
      networkStartAPMode();
      displayUpdate(STR_WLAN_ERROR, STR_OUTBOX_STORAGE_ERROR);
      return;
    }
    displayUpdate(STR_SAVED, STR_RESTARTING);
    Serial.println("[WIFI] WPS credentials saved. Restarting...");
    delay(2000);
    ESP.restart();
    return;
  }

  const uint32_t timeout = state == WpsState::AwaitIp ? IP_TIMEOUT_MS : WPS_PAIRING_TIMEOUT_MS;
  if (state == WpsState::Failed || state == WpsState::TimedOut || now - wpsStartedAt >= timeout)
  {
    Serial.println(state == WpsState::AwaitIp ? "[WIFI] WPS IP timeout" : "[WIFI] WPS failed or timed out");
    networkStartAPMode();
    displayUpdate(state == WpsState::Failed ? STR_WPS_FAILED : STR_WPS_TIMEOUT, STR_WLAN_ERROR);
  }
}

static bool stationReconnectAllowed()
{
  if (webServerMaintenanceActive())
  {
    return false;
  }
  const State state = roundControllerGetState();
  return state == STANDBY || state == FINISHED || state == MENU;
}

static void tickStation(uint32_t now)
{
  const int reason = staDisconnectReason.exchange(-1);
  if (reason >= 0)
  {
    staReconnectPolicy.onDisconnected(now);
    stationOnline = false;
    awaitingIp = false;
    Serial.printf("[WIFI] Disconnected (reason=%d)\n", reason);
  }

  const int bits = WiFi.getStatusBits();
  if (bits & STA_HAS_IP_BIT)
  {
    if (!stationOnline)
    {
      stationOnline = true;
      awaitingIp = false;
      staReconnectPolicy.onConnected();
      WiFi.setSleep(false);
      Serial.print("[WIFI] Reconnected! IP: ");
      Serial.print(WiFi.localIP());
      Serial.printf(" RSSI: %d dBm\n", WiFi.RSSI());
    }
    return;
  }

  stationOnline = false;
  const bool allowed = stationReconnectAllowed();
  if (bits & STA_CONNECTED_BIT)
  {
    if (!awaitingIp)
    {
      awaitingIp = true;
      associatedAt = now;
      Serial.println("[WIFI] Waiting for IP address");
    }
    if (allowed && now - associatedAt >= IP_TIMEOUT_MS && !stationHasIp())
    {
      associatedAt = now;
      staReconnectPolicy.onDisconnected(now);
      Serial.println("[WIFI] IP timeout; restarting association");
      if (!WiFi.reconnect()) { Serial.println("[WIFI] Association restart failed"); }
    }
    return;
  }

  awaitingIp = false;
  if (staReconnectPolicy.shouldAttemptReconnect(now, false, allowed))
  {
    // Unlike WiFi.reconnect(), this never tears down an association in progress.
    const esp_err_t result = esp_wifi_connect();
    Serial.printf("[WIFI] STA retry (driver=%d)\n", static_cast<int>(result));
  }
}

void wifiManagerTick(
  unsigned long currentMillis,
  const bool& provisioning,
  bool wpsPending,
  const String& chipId,
  const String& apPassword)
{
  const WpsState state = wpsState.load();
  if (state != WpsState::Off)
  {
    tickWps(state, currentMillis);
    return;
  }

  if (provisioning && wpsPending && !wpsScheduled)
  {
    wpsRequestTime = currentMillis;
    wpsScheduled = true;
  }
  if (provisioning && wpsScheduled && currentMillis - wpsRequestTime >= 500)
  {
    networkStartWPS();
    return;
  }

  if (!provisioning && staReconnectPolicy.isManaged())
  {
    tickStation(currentMillis);
  }

  if (provisioning)
  {
    dnsServer.processNextRequest();
    static unsigned long lastToggleMs = 0;
    static bool showIp = false;
    if (lastToggleMs == 0 || currentMillis - lastToggleMs >= 2500)
    {
      lastToggleMs = currentMillis;
      showIp = !showIp;

      const size_t suffixOffset = chipId.length() > 4 ? chipId.length() - 4 : 0;
      char apName[32];
      snprintf(apName, sizeof(apName), "%s%s", AP_SSID_PREFIX, chipId.c_str() + suffixOffset);
      char line1[32];
      snprintf(line1, sizeof(line1), STR_WIFI_AP_NAME_FORMAT, apName);

      char line2[32];
      if (showIp)
      {
        snprintf(line2, sizeof(line2), STR_WIFI_IP_FORMAT, WiFi.softAPIP().toString().c_str());
      }
      else
      {
        snprintf(line2, sizeof(line2), "%s", apPassword.c_str());
      }
      displayUpdate(line1, line2);
    }
  }
}

void wifiManagerStopProvisioningAndSetManual(bool& provisioning)
{
  if (!provisioning)
    return;

  Serial.println("[SYSTEM] Exiting WiFi setup -> Manual mode");
  resetWifiSession();
  webServerStop();
  dnsServer.stop();

  WiFi.disconnect();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_OFF);

  provisioning = false;
  displayUpdate(STR_READY, STR_MANUAL_MODE);
}

bool wifiManagerIsConnected()
{
  return staReconnectPolicy.isManaged() && stationHasIp();
}

String wifiManagerGetSSID()
{
  return WiFi.SSID();
}

String wifiManagerGetLocalIP()
{
  return WiFi.localIP().toString();
}
