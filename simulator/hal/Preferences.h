#pragma once

#include "Arduino.h"
#include <map>

// Session-only configuration. Confirmed results use the separate file outbox.
class Preferences
{
public:
  bool begin(const char* name, bool = false) { name_ = name; return true; }
  void end() { name_.clear(); }
  bool isKey(const char* key) { return store()[name_].count(key) != 0; }
  bool remove(const char* key) { return store()[name_].erase(key) != 0; }
  void clear() { store()[name_].clear(); }
  String getString(const char* key, const String& fallback = "")
  {
    const auto& values = store()[name_];
    const auto found = values.find(key);
    return found == values.end() ? fallback : found->second;
  }
  size_t putString(const char* key, const String& value)
  {
    store()[name_][key] = value;
    return value.size();
  }
  int getInt(const char* key, int fallback = 0)
  {
    const String value = getString(key);
    return value.empty() ? fallback : std::stoi(value);
  }
  size_t putInt(const char* key, int value) { putString(key, std::to_string(value)); return sizeof(value); }
  uint16_t getUShort(const char* key, uint16_t fallback = 0) { return static_cast<uint16_t>(getInt(key, fallback)); }
  size_t putUShort(const char* key, uint16_t value) { return putInt(key, value); }
  bool getBool(const char* key, bool fallback = false) { return getInt(key, fallback ? 1 : 0) != 0; }
  size_t putBool(const char* key, bool value) { return putInt(key, value ? 1 : 0); }

private:
  String name_;
  static std::map<String, std::map<String, String>>& store()
  {
    static std::map<String, std::map<String, String>> values;
    return values;
  }
};
