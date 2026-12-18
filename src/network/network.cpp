#include "network_defaults.h"
#include "network.h"
#include "wifi_manager.h"
#include "web_server.h"
#include "tcp_client.h"
#include "offline_buffer.h"
#include "remote_control.h"
#include "storage.h"
#include "display.h"
#include "round_controller.h"

#include <WiFi.h>

static bool provisioning = false;
static bool stationStartupPending = false;
static String deviceName;
static String serverIP;
static String chipId;
static String apPassword;
static uint16_t tcpPort = DEFAULT_TCP_PORT;

// Returns true if device is currently in AP provisioning mode
bool networkIsProvisioning()
{
  return provisioning;
}

static void startStationServices()
{
  stationStartupPending = false;
  webServerInitSTA(deviceName, serverIP, tcpPort, apPassword);
  tcpClientInit();
}

static bool connectStation(const String& ssid, const String& pass, Button* abortBtn)
{
  provisioning = false;
  const WifiConnectResult result = wifiManagerTryConnect(ssid, pass, deviceName, abortBtn);
  stationStartupPending = result == WifiConnectResult::RetryPending;
  if (result == WifiConnectResult::Connected)
  {
    startStationServices();
    return true;
  }
  return false;
}

void networkInit(Button *abortBtn)
{
  // Restore results even when no Wi-Fi credentials or server connection exist.
  if (!offlineBufferInit())
  {
    Serial.println("[OUTBOX] Recovery failed; storage preserved and official starts blocked");
  }
  remoteControlInit();
  if (!wifiManagerInit(chipId, apPassword))
  {
    WiFi.mode(WIFI_OFF);
    Serial.println("[NETWORK] Credential storage failed; administration disabled until restart");
    return;
  }

  storageLoadDevice(deviceName, serverIP, tcpPort, chipId);
  if (!tcpProtocolValidDeviceName(deviceName))
  {
    Serial.println("[NETWORK] Invalid stored device name; using device ID until corrected");
    deviceName = chipId;
  }

  String ssid, pass;
  if (storageLoadWiFi(ssid, pass))
  {
    if (connectStation(ssid, pass, abortBtn))
    {
      displayUpdate(deviceName.c_str(), WiFi.localIP().toString().c_str());
    }
    return;
  }

  // AP Provisioning Mode fallback (only when no credentials exist!)
  provisioning = true;
  wifiManagerStartAP(chipId, apPassword);
  webServerInitAP(deviceName, apPassword);
}

bool networkReconnectWiFi(Button *abortBtn)
{
  if (apPassword.length() == 0) { return false; }
  String ssid, pass;
  if (!storageLoadWiFi(ssid, pass))
  {
    return false;
  }

  if (wifiManagerIsConnected() && !stationStartupPending) { return true; }
  tcpClientDisconnect();
  webServerStop();
  return connectStation(ssid, pass, abortBtn);
}

void networkStartAPMode()
{
  if (apPassword.length() == 0) { return; }
  stationStartupPending = false;
  provisioning = true;
  wifiManagerStartAP(chipId, apPassword);
  webServerInitAP(deviceName, apPassword);
}


void networkTick(unsigned long currentMillis)
{
  const State roundState = roundControllerGetState();
  offlineBufferTick(roundState == STANDBY || roundState == FINISHED);
  wifiManagerTick(currentMillis, provisioning, webServerCheckAndClearWpsPending(), chipId, apPassword);
  if (stationStartupPending && roundControllerIsIdle() && wifiManagerIsConnected())
  {
    startStationServices();
  }
  webServerTick();
  const bool stationUnavailable = provisioning || stationStartupPending || !wifiManagerIsConnected();
  tcpClientTick(currentMillis, stationUnavailable, serverIP, tcpPort, chipId, deviceName);
  remoteControlSetPcConnected(networkIsServerConnected());
}

void networkStartWPS()
{
  stationStartupPending = false;
  provisioning = true;
  wifiManagerStartWPS();
}

void networkSendEvent(const char *event, int target, unsigned long timeMs)
{
  tcpClientSendEvent(chipId, deviceName, provisioning, event, target, timeMs);
}

bool networkIsWiFiConnected()
{
  return wifiManagerIsConnected();
}

bool networkIsServerConnected()
{
  return !provisioning && tcpClientIsConnected();
}

bool networkCanSetServer(const String& address, uint16_t port)
{
  return (address == serverIP && port == tcpPort) ||
    (offlineBufferGetCount() == 0 && !offlineBufferHasStorageError());
}

bool networkClearOutbox()
{
  tcpClientDisconnect();
  return offlineBufferClear();
}

const String &networkGetDeviceName()
{
  return deviceName;
}

const String &networkGetDeviceID()
{
  return chipId;
}

const String &networkGetServerIP()
{
  return serverIP;
}

String networkGetSSID()
{
  return wifiManagerGetSSID();
}

String networkGetLocalIP()
{
  return wifiManagerGetLocalIP();
}

uint16_t networkGetTCPPort()
{
  return tcpPort;
}

void networkResetCredentials()
{
  storageClearWiFi();
}

void networkResetSettings()
{
  if (offlineBufferGetCount() != 0 || offlineBufferHasStorageError()) { return; }
  storageClearDevice();
}

void networkStopProvisioningAndSetManual()
{
  wifiManagerStopProvisioningAndSetManual(provisioning);
}

const String& networkGetDevicePassword()
{
  return apPassword;
}
