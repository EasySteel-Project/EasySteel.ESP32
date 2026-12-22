#pragma once

#include <Arduino.h>

// --- WiFi Credentials ---
bool storageLoadWiFi(String &ssid, String &pass);
bool storageSaveWiFi(const String &ssid, const String &pass);
void storageClearWiFi();
bool storagePrepareWiFiForOta();

// --- Device Settings ---
void storageLoadDevice(String &name, String &serverIp, uint16_t &port, const String &fallbackName);
bool storageSaveDevice(const String &name, const String &serverIp, uint16_t port);
void storageClearDevice();

// --- Round Settings ---
int storageLoadTargetCount();
bool storageSaveTargetCount(int count);
int storageLoadRoundMode();
void storageSaveRoundMode(int mode);
int storageLoadScreensaverTimeout();
bool storageSaveScreensaverTimeout(int minutes);
int storageLoadPreparationDelay();
bool storageSavePreparationDelay(int seconds);
int storageLoadLanguage();
bool storageSaveLanguage(int language);

/// Load or create the stable device secret. Failure must disable network administration.
bool storageLoadDevicePassword(String& password, uint32_t (*randomWord)());
