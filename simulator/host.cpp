#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include "host.h"
#include "WiFi.h"
#include "network.h"
#include "tcp_client.h"
#include "outbox_storage.h"
#include "display.h"
#include <array>
#include <chrono>
#include <stdexcept>
#include <thread>

HostSerial Serial;
HostEsp ESP;

namespace
{
const auto startedAt = std::chrono::steady_clock::now();
std::array<bool, 64> pins = {};
String serverIp, deviceId, deviceName, outboxPath;
String noPassword = "Simulator: no physical device password";
uint16_t serverPort = DEFAULT_TCP_PORT;
HANDLE outboxLock = INVALID_HANDLE_VALUE;
}

unsigned long millis()
{
  return static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
    std::chrono::steady_clock::now() - startedAt).count());
}

unsigned long micros()
{
  return static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::microseconds>(
    std::chrono::steady_clock::now() - startedAt).count());
}

void delay(unsigned long milliseconds) { std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds)); }
uint32_t esp_random()
{
  uint32_t value = 0;
  // MinGW's random_device can repeat its sequence across process restarts.
  if (BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(&value), sizeof(value), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
  {
    throw std::runtime_error("Windows random generator failed");
  }
  return value;
}
int digitalRead(int pin) { return pin >= 0 && pin < 64 && pins[pin] ? LOW : HIGH; }
void hostSetPin(int pin, bool down) { pins.at(pin) = down; }

void hostConfigure(const String& server, uint16_t port, const String& id,
  const String& name, const String& outbox)
{
  serverIp = server;
  serverPort = port;
  deviceId = id;
  deviceName = name;
  outboxPath = outbox;
  if (outboxPath.empty())
  {
    return;
  }
  outboxLock = CreateFileA((outboxPath + ".lock").c_str(), GENERIC_READ | GENERIC_WRITE,
    0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
  if (outboxLock == INVALID_HANDLE_VALUE)
  {
    throw std::runtime_error("Cannot lock outbox. Check its directory and whether this device is already running.");
  }
}

void hostShutdown()
{
  tcpClientDisconnect();
  if (outboxLock != INVALID_HANDLE_VALUE)
  {
    CloseHandle(outboxLock);
    outboxLock = INVALID_HANDLE_VALUE;
  }
}

OutboxStorageReadResult outboxStorageRead(void* buffer, size_t capacity, size_t& length)
{
  length = 0;
  if (outboxPath.empty())
  {
    return OutboxStorageReadResult::Missing;
  }
  HANDLE file = CreateFileA(outboxPath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE)
  {
    return GetLastError() == ERROR_FILE_NOT_FOUND ? OutboxStorageReadResult::Missing : OutboxStorageReadResult::Failed;
  }
  LARGE_INTEGER size;
  DWORD read = 0;
  const bool loaded = GetFileSizeEx(file, &size) && size.QuadPart <= static_cast<LONGLONG>(capacity) &&
    ReadFile(file, buffer, static_cast<DWORD>(capacity), &read, nullptr);
  CloseHandle(file);
  length = read;
  return loaded ? OutboxStorageReadResult::Loaded : OutboxStorageReadResult::Failed;
}

bool outboxStorageWrite(const void* buffer, size_t length)
{
  if (outboxPath.empty())
  {
    // The firmware queue remains in RAM for this simulator session only.
    return true;
  }
  const String temporary = outboxPath + ".tmp";
  HANDLE file = CreateFileA(temporary.c_str(), GENERIC_WRITE, 0, nullptr,
    CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) { return false; }
  DWORD written = 0;
  const bool committed = WriteFile(file, buffer, static_cast<DWORD>(length), &written, nullptr) &&
    written == length && FlushFileBuffers(file);
  CloseHandle(file);
  return committed && MoveFileExA(temporary.c_str(), outboxPath.c_str(),
    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

bool networkIsProvisioning() { return false; }
bool networkIsWiFiConnected() { return hostNetworkEnabled; }
bool networkIsServerConnected() { return tcpClientIsConnected(); }
void networkSendEvent(const char* event, int target, unsigned long time)
{
  tcpClientSendEvent(deviceId, deviceName, false, event, target, time);
}
bool networkSendResult(unsigned long raw, unsigned long time, int misses, int penalties, const char* context)
{
  return tcpClientSendResult(false, raw, time, misses, penalties, context);
}
void networkTick(unsigned long now)
{
  tcpClientTick(now, false, serverIp, serverPort, deviceId, deviceName);
}
const String& networkGetDeviceName() { return deviceName; }
const String& networkGetDeviceID() { return deviceId; }
const String& networkGetServerIP() { return serverIp; }
const String& networkGetDevicePassword() { return noPassword; }
uint16_t networkGetTCPPort() { return serverPort; }
String networkGetSSID() { return "Simulator"; }
String networkGetLocalIP() { return "Host TCP adapter"; }
bool networkReconnectWiFi(Button*) { hostNetworkEnabled = true; return true; }
void networkStartAPMode() { Serial.println("[SIM] Provisioning is unavailable on the simulator"); }
void networkStartWPS() { networkStartAPMode(); }
void networkResetCredentials() { networkStartAPMode(); }

// OLED output is replaced by console snapshots in main.cpp. No scoring lives here.
bool displayInit() { return true; }
void displayUpdate(const char*, const char*) {}
void displayUpdateBigTime(const char*, const char*, const char*, float, int) {}
void displayUpdateStandby(const char*, const char*, unsigned long, int, bool, int, RoundMode, const char*, int) {}
void displayUpdateRunning(const char*, float, const bool*, int) {}
void displayUpdateFinished(const char*, int, const bool*, int, const char*) {}
void displayUpdateSplitDetail(int, int, int, const char*, const char*, int) {}
void displayUpdateReaction(const char*, int) {}
void displayShowStartupAnimation() {}
void displayUpdateMenuList(const char*, const char* const*, int, int, const char*) {}
void displayUpdateValueEdit(const char*, const char*, const char*, const char*, const char*) {}
void displayUpdateConfirmation(const char* title, const char* first, const char* second, const char*)
{
  std::cout << "[DISPLAY] " << title << " | " << first << " | " << second << std::endl;
}
void displayUpdateSensorMatrix(const bool*, int) {}
void displayUpdateDeviceInfo(const char*, const char*, const char*, const char*, unsigned long) {}
void displayScreensaverTick(unsigned long, const char*, bool) {}
void displayExitScreensaver() {}
