#pragma once
#include "WiFi.h"
struct DNSServer
{
  void start(int, const char*, MockIp) {}
  void stop() {}
  void processNextRequest() {}
};
