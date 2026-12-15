#pragma once
#include "esp_wifi.h"
constexpr int WPS_TYPE_PBC = 1;
struct esp_wps_config_t
{
  int wps_type;
  struct { char manufacturer[48], model_number[48], model_name[48], device_name[48]; } factory_info;
};
inline esp_err_t esp_wifi_wps_enable(esp_wps_config_t*) { return ESP_OK; }
inline esp_err_t esp_wifi_wps_start(int) { ++WiFi.wpsStarts; return ESP_OK; }
inline esp_err_t esp_wifi_wps_disable() { ++WiFi.wpsStops; return ESP_OK; }
