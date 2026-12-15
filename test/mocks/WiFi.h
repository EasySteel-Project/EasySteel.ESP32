#pragma once
#include "Arduino.h"
#include <cstring>

enum wl_status_t { WL_DISCONNECTED, WL_IDLE_STATUS, WL_CONNECTED, WL_CONNECT_FAILED };
enum WiFiEvent_t { ARDUINO_EVENT_WPS_ER_SUCCESS, ARDUINO_EVENT_WPS_ER_FAILED,
  ARDUINO_EVENT_WPS_ER_TIMEOUT, ARDUINO_EVENT_WIFI_STA_DISCONNECTED };
struct WiFiEventInfo_t { struct { uint8_t reason; } wifi_sta_disconnected; };
enum { WIFI_OFF, WIFI_STA, WIFI_AP_STA };
constexpr int STA_CONNECTED_BIT = 1 << 4;
constexpr int STA_HAS_IP_BIT = 1 << 5;

struct MockIp : String
{
  MockIp() : String("192.0.2.1") {}
  String toString() const { return *this; }
};

struct MockWiFi
{
  int radio = WIFI_OFF;
  bool autoReconnect = true;
  bool staleConnected = false;
  wl_status_t link = WL_DISCONNECTED;
  wl_status_t beginResult = WL_DISCONNECTED;
  int retries = 0;
  int forcedRestarts = 0;
  int wpsStarts = 0;
  int wpsStops = 0;
  void (*event)(WiFiEvent_t, WiFiEventInfo_t) = nullptr;

  void onEvent(void (*handler)(WiFiEvent_t, WiFiEventInfo_t)) { event = handler; }
  void setAutoReconnect(bool enabled) { autoReconnect = enabled; }
  void mode(int value) { radio = value; }
  void setHostname(const char*) {}
  void setSleep(bool) {}
  void softAP(const char*, const char*) {}
  void softAPdisconnect(bool) {}
  wl_status_t begin(const char* = nullptr, const char* = nullptr) { return link = beginResult; }
  wl_status_t status() const { return staleConnected ? WL_CONNECTED : link; }
  int getStatusBits() const
  {
    if (link == WL_CONNECTED) { return STA_CONNECTED_BIT | STA_HAS_IP_BIT; }
    return link == WL_IDLE_STATUS ? STA_CONNECTED_BIT : 0;
  }
  void disconnect() { link = WL_DISCONNECTED; }
  bool reconnect() { ++forcedRestarts; disconnect(); return true; }
  MockIp localIP() const { return {}; }
  MockIp softAPIP() const { return {}; }
  int RSSI() const { return -50; }
  String macAddress() const { return "00:11:22:33:44:55"; }
  String SSID() const { return "Test"; }
  String psk() const { return "password"; }
};
static MockWiFi WiFi;
struct MockEsp { int restarts = 0; void restart() { ++restarts; } };
static MockEsp ESP;
