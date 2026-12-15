#pragma once

#include <Arduino.h>

/// Initialize WiFi, chip ID, and a persistent random password. False disables administration.
bool wifiManagerInit(String& chipId, String& apPassword);

/// Start Access Point (AP) mode provisioning.
void wifiManagerStartAP(const String& chipId, const String& apPassword);

class Button;

enum class WifiConnectResult { Connected, RetryPending, Cancelled };

/// Only an explicit cancellation disables background retries.
WifiConnectResult wifiManagerTryConnect(const String& ssid, const String& pass, const String& hostname, Button* abortBtn);

/// Start WPS push-button pairing.
void wifiManagerStartWPS();

/// Tick WiFi/WPS state machine.
void wifiManagerTick(
  unsigned long currentMillis,
  const bool& provisioning,
  bool wpsPending,
  const String& chipId,
  const String& apPassword);

/// Stop AP provisioning and set device into manual offline mode.
void wifiManagerStopProvisioningAndSetManual(bool& provisioning);

/// Check if WiFi is connected in STA mode.
bool wifiManagerIsConnected();

/// Get SSID.
String wifiManagerGetSSID();

/// Get local IP address string.
String wifiManagerGetLocalIP();
