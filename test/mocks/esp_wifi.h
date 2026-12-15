#pragma once
#include "WiFi.h"
using esp_err_t = int;
constexpr esp_err_t ESP_OK = 0;
inline esp_err_t esp_wifi_connect() { ++WiFi.retries; return ESP_OK; }
