#pragma once

#include "Arduino.h"

constexpr int WL_CONNECTED = 3;
extern bool hostNetworkEnabled;

struct HostWiFi
{
  int status() const { return hostNetworkEnabled ? WL_CONNECTED : 0; }
  int32_t RSSI() const { return hostNetworkEnabled ? -52 : -100; }
  String macAddress() const { return "SIMULATOR"; }
};
extern HostWiFi WiFi;

class IPAddress
{
public:
  bool fromString(const String& value);
  explicit operator uint32_t() const { return address_; }
private:
  uint32_t address_ = 0;
};
