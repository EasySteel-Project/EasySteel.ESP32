#include "network_defaults.h"
#include "domain_limits.h"
#include "storage.h"
#include "round_mode.h"

#include <Preferences.h>
#include <cstring>

static Preferences prefs;

// ============================================================
// WiFi Credentials (namespace: "wifi")
// ============================================================

bool storageLoadWiFi(String &ssid, String &pass)
{
  ssid = "";
  pass = "";
  if (!prefs.begin("wifi", true)) { return false; }
  // Only installations without an atomic record may fall back to the legacy keys.
  if (prefs.isKey("credentials"))
  {
    const String pair = prefs.getString("credentials", "");
    prefs.end();
    if (pair.length() == 0) { return false; }
    const size_t length = static_cast<uint8_t>(pair[0]);
    if (length == 0 || length > 32 || pair.length() < length + 1 ||
        pair.length() > length + 1 + 64) { return false; }
    char name[33] = {};
    memcpy(name, pair.c_str() + 1, length);
    ssid = name;
    pass = pair.c_str() + 1 + length;
    return ssid.length() == length && pass.length() == pair.length() - length - 1;
  }
  ssid = prefs.getString("ssid", "");
  pass = prefs.getString("pass", "");
  prefs.end();
  return ssid.length() > 0;
}

bool storageSaveWiFi(const String &ssid, const String &pass)
{
  if (ssid.length() == 0 || ssid.length() > 32 || pass.length() > 64) { return false; }
  // Store the SSID length and both fields in one NVS commit.
  char encoded[1 + 32 + 64 + 1] = {};
  encoded[0] = static_cast<char>(ssid.length());
  memcpy(encoded + 1, ssid.c_str(), ssid.length());
  memcpy(encoded + 1 + ssid.length(), pass.c_str(), pass.length());
  if (!prefs.begin("wifi", false)) { return false; }
  const bool saved = prefs.putString("credentials", encoded) == 1 + ssid.length() + pass.length();
  prefs.end();
  return saved;
}

bool storagePrepareWiFiForOta()
{
  if (!prefs.begin("wifi", false)) { return false; }
  if (!prefs.isKey("credentials"))
  {
    prefs.end();
    return true;
  }
  prefs.end();
  String ssid, pass;
  if (!storageLoadWiFi(ssid, pass) || !prefs.begin("wifi", false)) { return false; }
  // Keep the atomic record authoritative until the old reader's keys are verified.
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
  const bool ready = prefs.getString("ssid", "") == ssid &&
    prefs.isKey("pass") && prefs.getString("pass", "") == pass && prefs.remove("credentials");
  prefs.end();
  return ready;
}

void storageClearWiFi()
{
  prefs.begin("wifi", false);
  prefs.clear();
  prefs.end();
  Serial.println("WiFi credentials cleared");
}

// ============================================================
// Device Settings (namespace: "device")
// ============================================================

void storageLoadDevice(String &name, String &serverIp, uint16_t &port, const String &fallbackName)
{
  prefs.begin("device", true);
  name = prefs.getString("name", "");
  serverIp = prefs.getString("serverIp", "");
  port = prefs.getUShort("port", DEFAULT_TCP_PORT);
  prefs.end();

  if (name.length() == 0)
  {
    name = fallbackName;
  }
}

bool storageSaveDevice(const String &name, const String &serverIp, uint16_t port)
{
  if (!prefs.begin("device", false))
  {
    return false;
  }
  const bool hadName = prefs.isKey("name");
  const String prevName = hadName ? prefs.getString("name", "") : String("");
  const bool hadIp = prefs.isKey("serverIp");
  const String prevIp = hadIp ? prefs.getString("serverIp", "") : String("");

  const bool nameSaved = prefs.putString("name", name) == name.length();
  const bool ipSaved = nameSaved && ((serverIp.length() == 0)
    ? (prefs.putString("serverIp", serverIp) == 0 && prefs.isKey("serverIp") && prefs.getString("serverIp", "missing") == "")
    : (prefs.putString("serverIp", serverIp) == serverIp.length()));
  const bool portSaved = ipSaved && (prefs.putUShort("port", port) == sizeof(port));

  if (!portSaved)
  {
    if (nameSaved)
    {
      if (hadName) { prefs.putString("name", prevName); } else { prefs.remove("name"); }
    }
    if (ipSaved)
    {
      if (hadIp) { prefs.putString("serverIp", prevIp); } else { prefs.remove("serverIp"); }
    }
    prefs.end();
    return false;
  }

  prefs.end();
  return true;
}

void storageClearDevice()
{
  prefs.begin("device", false);
  prefs.clear();
  prefs.end();
  Serial.println("Device settings cleared");
}

// ============================================================
// Round settings (namespace: "easysteel")
// ============================================================

int storageLoadTargetCount()
{
  if (!prefs.begin("easysteel", true))
  {
    return MAX_TARGETS;
  }
  int count = prefs.getInt("targets", MAX_TARGETS);
  prefs.end();
  if (count < 1 || count > MAX_TARGETS)
  {
    return MAX_TARGETS;
  }
  return count;
}

static bool saveRoundSetting(const char *key, int value)
{
  if (!prefs.begin("easysteel", false)) { return false; }
  const bool saved = prefs.putInt(key, value) == sizeof(value);
  prefs.end();
  return saved;
}

bool storageSaveTargetCount(int count)
{
  if (count < 1 || count > MAX_TARGETS)
  {
    return false;
  }
  return saveRoundSetting("targets", count);
}

int storageLoadRoundMode()
{
  prefs.begin("easysteel", true);
  int mode = prefs.getInt("game_mode", -1);
  if (mode < 0)
  {
    bool requireAll = prefs.getBool("require_all", false);
    mode = static_cast<int>(requireAll ? RoundMode::LegacyAllTargets : RoundMode::Competition);
  }
  prefs.end();
  return mode;
}

void storageSaveRoundMode(int mode)
{
  prefs.begin("easysteel", false);
  prefs.putInt("game_mode", mode);
  prefs.putBool("require_all", mode == static_cast<int>(RoundMode::LegacyAllTargets));
  prefs.end();
}


int storageLoadScreensaverTimeout()
{
  prefs.begin("easysteel", true);
  int timeout = prefs.getInt("screensaver", 5); // Default 5 minutes
  prefs.end();
  return timeout;
}

bool storageSaveScreensaverTimeout(int minutes)
{
  return saveRoundSetting("screensaver", minutes);
}

int storageLoadPreparationDelay()
{
  prefs.begin("easysteel", true);
  int delay = prefs.getInt("prep_delay", 0);
  prefs.end();
  if (delay < 0 || delay > 30)
  {
    delay = 0;
  }
  return delay;
}

bool storageSavePreparationDelay(int seconds)
{
  if (seconds < 0)
  {
    seconds = 0;
  }
  else if (seconds > 30)
  {
    seconds = 30;
  }
  return saveRoundSetting("prep_delay", seconds);
}

int storageLoadLanguage()
{
  prefs.begin("easysteel", true);
  int lang = prefs.getInt("lang", 0); // Default 0 (DE)
  prefs.end();
  return lang;
}

bool storageSaveLanguage(int language)
{
  return saveRoundSetting("lang", language);
}

bool storageLoadDevicePassword(String& password, uint32_t (*randomWord)())
{
  password = "";
  if (!prefs.begin("security", false)) { return false; }
  String stored = prefs.getString("password", "");
  if (stored.length() == 0 && randomWord)
  {
    char generated[17];
    snprintf(generated, sizeof(generated), "%08lx%08lx",
      static_cast<unsigned long>(randomWord()), static_cast<unsigned long>(randomWord()));
    if (prefs.putString("password", generated) != 16)
    {
      prefs.end();
      return false;
    }
    stored = prefs.getString("password", "");
  }
  prefs.end();
  if (stored.length() != 16) { return false; }
  for (size_t index = 0; index < stored.length(); index++)
  {
    const char value = stored[index];
    if (!((value >= '0' && value <= '9') || (value >= 'a' && value <= 'f'))) { return false; }
  }
  password = stored;
  return true;
}
