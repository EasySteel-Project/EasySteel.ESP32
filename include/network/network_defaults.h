#pragma once

#include <stdint.h>

// --- Network Settings ---
constexpr const char *AP_SSID_PREFIX = "EasySteel_"; // + last 4 MAC chars
constexpr uint16_t DEFAULT_TCP_PORT = 53421;                  // Default timing-event TCP server port
constexpr unsigned long WIFI_CONNECT_TIMEOUT_MS = 10000;
