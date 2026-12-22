#include "network_defaults.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include "host.h"
#include "hw_pins.h"
#include "WiFi.h"
#include "network.h"
#include "tcp_client.h"
#include "outbox_storage.h"
#include "offline_buffer.h"
#include "display.h"
#include "watchdog.h"
#include <algorithm>
#include <array>
#include <iterator>
#include <chrono>
#include <cstring>
#include <stdexcept>
#include <thread>

HostSerial Serial;
HostEsp ESP;

namespace
{
const auto startedAt = std::chrono::steady_clock::now();
std::array<bool, 64> pins = {};
std::array<bool, 64> outputPins = {};
std::array<uint8_t, 1024> lastOledBuffer = {};
uint8_t lastOledContrast = 0xFF;
bool hasOledFrame = false;
bool pipeOutputEnabled = false;
String serverIp, deviceId, deviceName, outboxPath;
String noPassword = "Simulator: no physical device password";
uint16_t serverPort = DEFAULT_TCP_PORT;
HANDLE outboxLock = INVALID_HANDLE_VALUE;

std::string encodeBase64(const uint8_t* data, size_t length)
{
  static constexpr char TABLE[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve(((length + 2) / 3) * 4);
  for (size_t i = 0; i < length; i += 3)
  {
    const uint32_t octetA = data[i];
    const uint32_t octetB = (i + 1 < length) ? data[i + 1] : 0;
    const uint32_t octetC = (i + 2 < length) ? data[i + 2] : 0;
    const uint32_t triple = (octetA << 16) | (octetB << 8) | octetC;
    out.push_back(TABLE[(triple >> 18) & 0x3F]);
    out.push_back(TABLE[(triple >> 12) & 0x3F]);
    out.push_back((i + 1 < length) ? TABLE[(triple >> 6) & 0x3F] : '=');
    out.push_back((i + 2 < length) ? TABLE[triple & 0x3F] : '=');
  }
  return out;
}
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
void digitalWrite(int pin, int value)
{
  if (pin < 0 || pin >= 64)
  {
    return;
  }
  const bool high = (value != LOW);
  const bool changed = (outputPins[pin] != high);
  outputPins[pin] = high;
  if (!changed || !pipeOutputEnabled)
  {
    return;
  }
  if (pin == BUZZER_PIN)
  {
    std::cout << "@buzzer " << (high ? "1" : "0") << std::endl;
  }
  else if (pin == LED_RED_PIN ||
    std::find(std::begin(LED_GRN_PINS), std::end(LED_GRN_PINS), pin) != std::end(LED_GRN_PINS))
  {
    std::cout << "@leds " << (outputPins[LED_RED_PIN] ? '1' : '0');
    for (int targetPin : LED_GRN_PINS)
    {
      std::cout << (outputPins[targetPin] ? '1' : '0');
    }
    std::cout << std::endl;
  }
}
void hostSetPin(int pin, bool down) { pins.at(pin) = down; }
void hostSetPipeMode(bool enabled) { pipeOutputEnabled = enabled; }
bool hostGetOutputPin(int pin) { return pin >= 0 && pin < 64 && outputPins[pin]; }

static void hostEmitCurrentOled()
{
  if (!pipeOutputEnabled || !hasOledFrame)
  {
    return;
  }
  std::cout << "@oled " << static_cast<int>(lastOledContrast) << ' '
    << encodeBase64(lastOledBuffer.data(), lastOledBuffer.size()) << std::endl;
}

void hostOnOledDisplay(const uint8_t* framebuffer, size_t size, uint8_t contrast)
{
  if (framebuffer == nullptr || size != lastOledBuffer.size())
  {
    return;
  }
  const bool changed = !hasOledFrame || contrast != lastOledContrast ||
    std::memcmp(lastOledBuffer.data(), framebuffer, size) != 0;
  std::memcpy(lastOledBuffer.data(), framebuffer, size);
  lastOledContrast = contrast;
  hasOledFrame = true;
  if (changed)
  {
    hostEmitCurrentOled();
  }
}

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
bool networkClearOutbox()
{
  tcpClientDisconnect();
  return offlineBufferClear();
}
void networkSendEvent(const char* event, int target, unsigned long time)
{
  tcpClientSendEvent(deviceId, deviceName, false, event, target, time);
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

void watchdogInit(uint32_t) {}
void watchdogFeed() {}
void watchdogDisable() {}
void watchdogEnable() {}
