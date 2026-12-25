#ifndef MOCK_PREFERENCES_H
#define MOCK_PREFERENCES_H

#include "Arduino.h"
#include <map>
#include <string>

class Preferences {
private:
    std::string currentNs;
    static std::map<std::string, std::map<std::string, std::string>>& getStore() {
        static std::map<std::string, std::map<std::string, std::string>> store;
        return store;
    }

    static bool shouldFailWrite() {
        if (failWrite) { return true; }
        if (failOnWriteCall > 0) {
            --failOnWriteCall;
            if (failOnWriteCall == 0) { return true; }
        }
        return false;
    }

public:
    static bool failOpen;
    static bool failWrite;
    static int failOnWriteCall;
    bool isKey(const char* key) { return getStore()[currentNs].count(key) != 0; }
    bool remove(const char* key) { return !failWrite && getStore()[currentNs].erase(key) != 0; }
    bool begin(const char* name, bool readOnly = false) {
        if (failOpen) { return false; }
        currentNs = name ? name : "";
        return true;
    }

    void end() {
        currentNs.clear();
    }

    String getString(const char* key, const String& defaultValue = "") {
        auto& store = getStore();
        if (store.find(currentNs) != store.end() && store[currentNs].find(key) != store[currentNs].end()) {
            return String(store[currentNs][key]);
        }
        return defaultValue;
    }

    size_t putString(const char* key, const String& value) {
        if (shouldFailWrite()) { return 0; }
        getStore()[currentNs][key] = value.c_str();
        return value.length();
    }

    uint16_t getUShort(const char* key, uint16_t defaultValue = 0) {
        auto& store = getStore();
        if (store.find(currentNs) != store.end() && store[currentNs].find(key) != store[currentNs].end()) {
            return static_cast<uint16_t>(std::stoi(store[currentNs][key]));
        }
        return defaultValue;
    }

    size_t putUShort(const char* key, uint16_t value) {
        if (shouldFailWrite()) { return 0; }
        getStore()[currentNs][key] = std::to_string(value);
        return sizeof(value);
    }

    int getInt(const char* key, int defaultValue = 0) {
        auto& store = getStore();
        if (store.find(currentNs) != store.end() && store[currentNs].find(key) != store[currentNs].end()) {
            return std::stoi(store[currentNs][key]);
        }
        return defaultValue;
    }

    size_t putInt(const char* key, int value) {
        if (shouldFailWrite()) { return 0; }
        getStore()[currentNs][key] = std::to_string(value);
        return sizeof(value);
    }

    bool getBool(const char* key, bool defaultValue = false) {
        auto& store = getStore();
        if (store.find(currentNs) != store.end() && store[currentNs].find(key) != store[currentNs].end()) {
            return store[currentNs][key] == "1";
        }
        return defaultValue;
    }

    size_t putBool(const char* key, bool value) {
        getStore()[currentNs][key] = value ? "1" : "0";
        return sizeof(value);
    }

    void clear() {
        getStore()[currentNs].clear();
    }

    static void resetAllStores() {
        getStore().clear();
        failOpen = false;
        failWrite = false;
        failOnWriteCall = 0;
    }
};

#endif // MOCK_PREFERENCES_H
