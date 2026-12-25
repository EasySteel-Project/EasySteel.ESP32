#pragma once

#include <cstddef>
#include <cstdio>
#include <cstring>
#include "ui_strings.h"

constexpr size_t DISPLAY_MAX_LINE_CHARS = 21;

inline void displayFormatPenaltySeconds(char *buffer, size_t bufferSize, unsigned long penaltyTimeMs)
{
  const unsigned long seconds = penaltyTimeMs / 1000;
  const unsigned long millis = penaltyTimeMs % 1000;
  if (millis == 0)
  {
    snprintf(buffer, bufferSize, "%lu", seconds);
    return;
  }
  snprintf(buffer, bufferSize, "%lu.%03lu", seconds, millis);
}

inline void displayFormatStandbyLastTime(
  char *buffer,
  size_t bufferSize,
  unsigned long lastTimeMs,
  int penaltyCount,
  unsigned long appliedPenaltyTimeMs)
{
  const unsigned long secs = lastTimeMs / 1000;
  const unsigned long ms = lastTimeMs % 1000;
  if (penaltyCount <= 0)
  {
    snprintf(buffer, bufferSize, STR_LAST_TIME_FORMAT, secs, ms);
    return;
  }

  char seconds[16];
  displayFormatPenaltySeconds(seconds, sizeof(seconds), appliedPenaltyTimeMs);
  int written = snprintf(buffer, bufferSize, STR_LAST_TIME_PENALTY_FORMAT, secs, ms, seconds);
  if (written >= 0 && static_cast<size_t>(written) <= DISPLAY_MAX_LINE_CHARS &&
      static_cast<size_t>(written) < bufferSize)
  {
    return;
  }

  // Compact fractional penalty to tenths when full millisecond detail exceeds one OLED line.
  const unsigned long penaltySecs = appliedPenaltyTimeMs / 1000;
  const unsigned long penaltyTenths = (appliedPenaltyTimeMs % 1000) / 100;
  snprintf(seconds, sizeof(seconds), "%lu.%lu", penaltySecs, penaltyTenths);
  written = snprintf(buffer, bufferSize, STR_LAST_TIME_PENALTY_FORMAT, secs, ms, seconds);
  if (written >= 0 && static_cast<size_t>(written) <= DISPLAY_MAX_LINE_CHARS &&
      static_cast<size_t>(written) < bufferSize)
  {
    return;
  }

  snprintf(seconds, sizeof(seconds), "%lu", penaltySecs);
  snprintf(buffer, bufferSize, STR_LAST_TIME_PENALTY_FORMAT, secs, ms, seconds);
}

inline void displayFormatUptimeLine(
  char *buffer,
  size_t bufferSize,
  unsigned long uptimeSec,
  const char *deviceId)
{
  const char *idDisplay = (deviceId && deviceId[0] != '\0') ? deviceId : STR_VALUE_UNAVAILABLE;
  const size_t idLen = strlen(idDisplay);
  if (idLen > 6)
  {
    idDisplay += idLen - 6;
  }

  if (uptimeSec < 3600UL)
  {
    const unsigned long mins = uptimeSec / 60;
    const unsigned long secs = uptimeSec % 60;
    snprintf(buffer, bufferSize, STR_DEVICE_INFO_UPTIME_FORMAT, mins, secs, idDisplay);
    return;
  }

  if (uptimeSec < 360000UL)
  {
    const unsigned long hours = uptimeSec / 3600UL;
    const unsigned long mins = (uptimeSec % 3600UL) / 60UL;
    snprintf(buffer, bufferSize, "Up: %luh%02lum ID: %.6s", hours, mins, idDisplay);
    return;
  }

  const unsigned long days = uptimeSec / 86400UL;
  if (days < 100UL)
  {
    const unsigned long hours = (uptimeSec % 86400UL) / 3600UL;
    snprintf(buffer, bufferSize, "Up: %lud%02luh ID: %.6s", days, hours, idDisplay);
    return;
  }

  snprintf(buffer, bufferSize, "Up: %lud ID: %.6s", days, idDisplay);
}
