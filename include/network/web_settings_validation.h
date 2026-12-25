#pragma once

#include <stdint.h>

constexpr uint32_t WEB_SETTINGS_MIN_TCP_PORT = 1;
constexpr uint32_t WEB_SETTINGS_MAX_TCP_PORT = 65535;
constexpr uint32_t WEB_SETTINGS_MIN_PREP_DELAY_SECONDS = 0;
constexpr uint32_t WEB_SETTINGS_MAX_PREP_DELAY_SECONDS = 30;

inline bool webSettingsParseUintInRange(
  const char *text,
  uint32_t minValue,
  uint32_t maxValue,
  uint32_t &outValue)
{
  if (!text || text[0] == '\0')
  {
    return false;
  }

  uint32_t value = 0;
  for (const unsigned char *p = reinterpret_cast<const unsigned char *>(text); *p != '\0'; ++p)
  {
    if (*p < '0' || *p > '9')
    {
      return false;
    }

    const uint32_t digit = static_cast<uint32_t>(*p - '0');
    if (digit > maxValue || value > (maxValue - digit) / 10U)
    {
      return false;
    }

    value = (value * 10U) + digit;
  }

  if (value < minValue)
  {
    return false;
  }

  outValue = value;
  return true;
}

inline bool webSettingsParsePort(const char *text, uint16_t &portOut)
{
  uint32_t parsed = 0;
  if (!webSettingsParseUintInRange(text, WEB_SETTINGS_MIN_TCP_PORT, WEB_SETTINGS_MAX_TCP_PORT, parsed))
  {
    return false;
  }

  portOut = static_cast<uint16_t>(parsed);
  return true;
}

inline bool webSettingsParsePreparationDelay(const char *text, int &delayOut)
{
  uint32_t parsed = 0;
  if (!webSettingsParseUintInRange(
        text,
        WEB_SETTINGS_MIN_PREP_DELAY_SECONDS,
        WEB_SETTINGS_MAX_PREP_DELAY_SECONDS,
        parsed))
  {
    return false;
  }

  delayOut = static_cast<int>(parsed);
  return true;
}

template <typename SaveDeviceFn, typename SetDelayFn>
inline bool webSettingsCommit(
  bool hasDelayUpdate,
  int previousDelay,
  int nextDelay,
  SaveDeviceFn saveDevice,
  SetDelayFn setDelay)
{
  const bool delayChanged = hasDelayUpdate && (nextDelay != previousDelay);
  if (delayChanged && !setDelay(nextDelay))
  {
    return false;
  }

  if (!saveDevice())
  {
    if (delayChanged)
    {
      setDelay(previousDelay);
    }
    return false;
  }

  return true;
}
