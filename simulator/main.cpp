#include "network_defaults.h"
#include "domain_limits.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <conio.h>
#include "host.h"
#include "hw_pins.h"
#include "WiFi.h"
#include "round_controller.h"
#include "scoring_rules.h"
#include "round_result.h"
#include "network.h"
#include "offline_buffer.h"
#include "remote_control.h"
#include "tcp_client.h"
#include "display.h"
#include "ui_strings.h"
#include "buzzer.h"
#include "leds.h"
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <algorithm>
#include <ArduinoJson.h>

extern void onSensorHitIdx(int target);

namespace
{
Button startButton(BTN_START_PIN), stopButton(BTN_STOP_PIN), resetButton(BTN_RESET_PIN);
RoundSettings roundSettings;
HwButtons buttons{startButton, stopButton, resetButton};
struct HeldButton { int pin; unsigned long releasedAt; };
HeldButton held{-1, 0};
bool manualHeld[3] = {false, false, false};
unsigned long inputAvailableAt = 0;
bool pipeMode = false;

int buttonIndexFromName(const String& name)
{
  if (name == "start") { return 0; }
  if (name == "stop") { return 1; }
  if (name == "reset") { return 2; }
  return -1;
}

int buttonPinFromIndex(int index)
{
  if (index == 0) { return BTN_START_PIN; }
  if (index == 1) { return BTN_STOP_PIN; }
  return BTN_RESET_PIN;
}

bool anyManualHeld()
{
  return manualHeld[0] || manualHeld[1] || manualHeld[2];
}

bool inputBusy()
{
  return held.pin >= 0 || anyManualHeld() || static_cast<int32_t>(millis() - inputAvailableAt) < 0;
}

const char* stateName()
{
  switch (roundControllerGetState())
  {
    case STANDBY: return "standby";
    case DELAY: return "delay";
    case RUNNING: return "running";
    case FINISHED: return "finished";
    case MENU: return "menu";
    case FALSE_START: return "false_start";
  }
  return "unknown";
}

void status()
{
  std::cout << "[SIM] state=" << stateName() << " connected=" << networkIsServerConnected()
    << " elapsedMs=" << roundControllerGetElapsedMs(millis())
    << " misses=" << roundControllerGetAutomaticMissCount()
    << " penalties=" << roundControllerGetPenaltyCount()
    << " pending=" << roundResultIsPending() << " outbox=" << offlineBufferGetCount()
    << " storageError=" << offlineBufferHasStorageError()
    << " context=" << roundControllerGetContextId() << " stage=" << roundControllerGetStageName() << std::endl;
  int targets[MAX_RECORDED_HITS];
  unsigned long splits[MAX_RECORDED_HITS];
  const int count = roundControllerGetRecordedHits(targets, splits, MAX_RECORDED_HITS);
  for (int index = 0; index < count; ++index)
  {
    std::cout << "[SIM] Split target=" << targets[index] << " timeMs=" << splits[index] << std::endl;
  }
}

void publishSnapshot()
{
  JsonDocument document;
  document["schemaVersion"] = 1;
  document["state"] = stateName();
  document["connected"] = networkIsServerConnected();
  document["networkEnabled"] = hostNetworkEnabled;
  document["elapsedMs"] = roundControllerGetElapsedMs(millis());
  document["countdownMs"] = roundControllerGetStartDelayRemainingMs(millis());
  document["misses"] = roundControllerGetAutomaticMissCount();
  document["penalties"] = roundControllerGetPenaltyCount();
  document["pending"] = roundResultIsPending();
  if (roundResultIsPending()) { document["pendingRunId"] = roundControllerGetPendingOfficialRunId(); }
  document["outbox"] = offlineBufferGetCount();
  document["storageError"] = offlineBufferHasStorageError();
  document["inputBusy"] = inputBusy();
  document["targetCount"] = roundControllerGetTargetCount();
  document["mode"] = roundControllerGetRoundMode();
  document["preparationSeconds"] = roundControllerGetPreparationDelay();
  document["context"] = roundControllerGetContextId();
  document["stage"] = roundControllerGetStageName();
  document["ledRed"] = hostGetOutputPin(LED_RED_PIN);
  JsonArray ledTargets = document["ledTargets"].to<JsonArray>();
  for (int index = 0; index < MAX_TARGETS; ++index)
  {
    ledTargets.add(hostGetOutputPin(LED_GRN_PINS[index]));
  }
  document["buzzer"] = hostGetOutputPin(BUZZER_PIN);
  bool mask[MAX_TARGETS] = {};
  roundControllerGetHitMask(mask, MAX_TARGETS);
  JsonArray hits = document["hits"].to<JsonArray>();
  for (int index = 0; index < MAX_TARGETS; ++index) { hits.add(mask[index]); }
  int targets[MAX_RECORDED_HITS];
  unsigned long times[MAX_RECORDED_HITS];
  const int count = roundControllerGetRecordedHits(targets, times, MAX_RECORDED_HITS);
  JsonArray splits = document["splits"].to<JsonArray>();
  for (int index = 0; index < count; ++index)
  {
    JsonObject split = splits.add<JsonObject>();
    split["target"] = targets[index];
    split["timeMs"] = times[index];
  }
  std::string json;
  serializeJson(document, json);
  std::cout << "@state " << json << std::endl;
}

void help()
{
  std::cout << "Commands (press Enter):\n"
    "  start / stop / reset   Simulate a short physical button press\n"
    "  hold / release <btn>   Hold or release physical start/stop/reset button\n"
    "  hit 0..4               Sensor hit (0 = Stop plate)\n"
    "  confirm / discard      Confirm finished result / hold Reset to discard\n"
    "  penalty                Short Stop press in finished state\n"
    "  drill                  Enter local Reaction Drill (idle only); Reset exits\n"
    "  targets 1..5 / prep 0..30   Round settings (idle only)\n"
    "  offline / online       Disconnect / enable automatic reconnect\n"
    "  status / help / quit\n"
    "  wait 0..60000          Delay next command; firmware keeps ticking\n"
    "  await connected|running|finished|standby|drained   Wait up to 15 seconds\n"
    "Simulation results are test data. Use a separate RangeControl database.\n" << std::flush;
}

void press(int pin, unsigned long duration = 120)
{
  if (inputBusy()) { throw std::runtime_error("Button debounce/cooldown is still active"); }
  hostSetPin(pin, true);
  held = {pin, millis() + duration};
  inputAvailableAt = held.releasedAt + 350;
}

bool condition(const String& wanted)
{
  if (wanted == "connected") { return networkIsServerConnected(); }
  if (wanted == "drained") { return offlineBufferGetCount() == 0 && !roundResultIsPending() && held.pin < 0; }
  return wanted == stateName();
}

bool readConsoleLine(String& line, String& partial)
{
  while (_kbhit())
  {
    const int value = _getch();
    if (value == 0 || value == 224) { _getch(); continue; }
    if (value == 3) { line = "quit"; return true; }
    if (value == '\r')
    {
      std::cout << std::endl;
      line.swap(partial);
      partial.clear();
      return true;
    }
    if (value == '\b')
    {
      if (!partial.empty()) { partial.pop_back(); std::cout << "\b \b" << std::flush; }
    }
    else if (value >= 32 && value <= 126 && partial.size() < 256)
    {
      partial += static_cast<char>(value);
      std::cout << static_cast<char>(value) << std::flush;
    }
  }
  return false;
}

bool readPipeLine(String& line, String& partial)
{
  HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
  DWORD available = 0;
  if (!PeekNamedPipe(input, nullptr, 0, nullptr, &available, nullptr))
  {
    if (GetLastError() == ERROR_BROKEN_PIPE) { line = "quit"; return true; }
    throw std::runtime_error("--pipe requires redirected standard input");
  }
  // Bound command input work per tick; a closed parent pipe terminates the worker.
  const DWORD budget = available < 256 ? available : 256;
  for (DWORD index = 0; index < budget; ++index)
  {
    char value;
    DWORD read = 0;
    if (!ReadFile(input, &value, 1, &read, nullptr) || read != 1) { line = "quit"; return true; }
    if (value == '\n') { line.swap(partial); partial.clear(); return true; }
    if (partial.size() >= 256) { throw std::runtime_error("Control command exceeds 256 bytes"); }
    partial += value;
  }
  return false;
}

int run(int argc, char** argv)
{
  String server = "127.0.0.1", id = "sim-lane-1", name = "SIM Lane 1", outbox, scriptPath;
  uint16_t port = DEFAULT_TCP_PORT;
  for (int index = 1; index < argc; ++index)
  {
    const String option = argv[index];
    if (option == "--help")
    {
      std::cout << "EasySteel simulator [--server IPv4] [--port 53421] [--id sim-lane-1] "
        "[--name NAME] [--outbox FILE] [--script FILE] [--pipe]\n";
      help();
      return 0;
    }
    if (option == "--pipe") { pipeMode = true; continue; }
    if (++index >= argc) { throw std::runtime_error("Missing option value: " + option); }
    const String value = argv[index];
    if (option == "--server") { server = value; }
    else if (option == "--id") { id = value; }
    else if (option == "--name") { name = value; }
    else if (option == "--outbox") { outbox = value; }
    else if (option == "--script") { scriptPath = value; }
    else if (option == "--port")
    {
      size_t consumed;
      const int number = std::stoi(value, &consumed);
      if (number < 1 || number > 65535 || consumed != value.size()) { throw std::runtime_error("Invalid port"); }
      port = static_cast<uint16_t>(number);
    }
    else { throw std::runtime_error("Unknown option: " + option); }
  }
  if (id.empty() || id.size() > 31 || id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.:") != String::npos)
  {
    throw std::runtime_error("Device ID must contain 1..31 ASCII identifier characters");
  }
  if (name.empty() || name.size() > 31 || !std::all_of(name.begin(), name.end(), [](unsigned char value) { return value >= 32 && value <= 126; }))
  {
    throw std::runtime_error("Device name must contain 1..31 printable bytes");
  }
  IPAddress address;
  if (!address.fromString(server)) { throw std::runtime_error("--server must be an IPv4 address"); }
  if (pipeMode && !scriptPath.empty()) { throw std::runtime_error("Use either --pipe or --script"); }
  std::ifstream script;
  if (!scriptPath.empty())
  {
    script.open(scriptPath);
    if (!script) { throw std::runtime_error("Cannot open script: " + scriptPath); }
  }
  hostConfigure(server, port, id, name, outbox);
  if (!offlineBufferInit()) { throw std::runtime_error("Outbox invalid/unreadable; retained without repair: " + outbox); }
  startButton.init(); stopButton.init(); resetButton.init();
  displayInit();
  remoteControlInit();
  roundControllerInit(buttons, roundSettings);
  roundSettings.language = Language::EN;
  i18nSetLanguage(roundSettings.language);
  hostSetPipeMode(pipeMode);
  if (pipeMode)
  {
    displayShowStartupAnimation();
    displayUpdate(STR_READY, STR_PRESS_START);
  }
  tcpClientInit();
  std::cout << "EasySteel SIMULATOR | " << id << " | " << server << ':' << port
    << " | outbox=" << (outbox.empty() ? "session-only" : outbox) << std::endl;
  help();
  status();
  unsigned long waitStarted = 0, waitDuration = 0, awaitStarted = 0;
  String awaiting, partial;
  State lastState = roundControllerGetState();
  bool lastConnected = false;
  size_t lastOutbox = offlineBufferGetCount();
  unsigned long lastSnapshotAt = 0;
  while (true)
  {
    // Match the firmware loop: network maintenance precedes physical input sampling.
    networkTick(millis());
    remoteControlSetPcConnected(networkIsServerConnected());
    const unsigned long now = millis();
    startButton.update(now); stopButton.update(now); resetButton.update(now);
    // A delayed Windows time slice can span an entire short press. Wait for
    // firmware debounce to observe it before releasing the simulated pin.
    if (held.pin >= 0 && static_cast<int32_t>(now - held.releasedAt) >= 0 &&
        (held.pin == BTN_START_PIN ? startButton : held.pin == BTN_STOP_PIN ? stopButton : resetButton).isDown())
    {
      hostSetPin(held.pin, false);
      held.pin = -1;
      inputAvailableAt = now + 350;
    }
    buzzerTick(now);
    roundControllerTick(now);
    remoteControlTick(now);
    offlineBufferTick(roundControllerGetState() == STANDBY || roundControllerGetState() == FINISHED);
    if (pipeMode && now - lastSnapshotAt >= 100)
    {
      publishSnapshot();
      lastSnapshotAt = now;
    }
    if (lastState != roundControllerGetState() || lastConnected != networkIsServerConnected() || lastOutbox != offlineBufferGetCount())
    {
      status();
      lastState = roundControllerGetState();
      lastConnected = networkIsServerConnected();
      lastOutbox = offlineBufferGetCount();
    }
    if (!awaiting.empty())
    {
      if (condition(awaiting)) { awaiting.clear(); }
      else if (now - awaitStarted > 15000) { throw std::runtime_error("Timed out awaiting " + awaiting); }
    }
    if (awaiting.empty() && now - waitStarted >= waitDuration)
    {
      String line;
      const bool available = script.is_open() ? static_cast<bool>(std::getline(script, line)) :
        (pipeMode ? readPipeLine(line, partial) : readConsoleLine(line, partial));
      if (script.is_open() && !available) { return 0; }
      if (available)
      {
        if (!line.empty() && line.back() == '\r') { line.pop_back(); }
        if (script.is_open() || pipeMode) { std::cout << "[COMMAND] " << line << std::endl; }
        try
        {
          std::istringstream input(line);
          String command, argument, extra;
          input >> command >> argument >> extra;
          if (command.empty() || command[0] == '#') { continue; }
          if (!extra.empty()) { throw std::runtime_error("Too many command arguments"); }
          const bool needsArgument = command == "hit" || command == "mode" || command == "targets" ||
            command == "prep" || command == "wait" || command == "await" ||
            command == "hold" || command == "release";
          if (!needsArgument && !argument.empty()) { throw std::runtime_error("Command takes no argument"); }
          if (command == "quit") { return 0; }
          else if (command == "help") { help(); }
          else if (command == "status") { status(); }
          else if (command == "start") { press(BTN_START_PIN); }
          else if (command == "stop") { press(BTN_STOP_PIN); }
          else if (command == "reset") { press(BTN_RESET_PIN); }
          else if (command == "hold")
          {
            const int buttonIndex = buttonIndexFromName(argument);
            if (buttonIndex < 0) { throw std::runtime_error("hold requires start, stop, or reset"); }
            if (held.pin >= 0) { throw std::runtime_error("Button press is still active"); }
            manualHeld[buttonIndex] = true;
            hostSetPin(buttonPinFromIndex(buttonIndex), true);
          }
          else if (command == "release")
          {
            if (argument == "all")
            {
              for (int index = 0; index < 3; ++index)
              {
                manualHeld[index] = false;
                hostSetPin(buttonPinFromIndex(index), false);
              }
            }
            else
            {
              const int buttonIndex = buttonIndexFromName(argument);
              if (buttonIndex < 0) { throw std::runtime_error("release requires start, stop, reset, or all"); }
              manualHeld[buttonIndex] = false;
              hostSetPin(buttonPinFromIndex(buttonIndex), false);
            }
          }
          else if (command == "drill")
          {
            if (held.pin >= 0 || !roundControllerSetRoundMode(static_cast<int>(RoundMode::ReactionDrill)))
            { throw std::runtime_error("Reaction Drill requires Standby"); }
          }
          else if (command == "confirm" || command == "discard" || command == "penalty")
          {
            if (roundControllerGetState() != FINISHED) { throw std::runtime_error("Requires a finished round"); }
            press(command == "penalty" ? BTN_STOP_PIN : BTN_RESET_PIN, command == "discard" ? 1750 : 120);
          }
          else if (command == "offline") { hostNetworkEnabled = false; tcpClientDisconnect(); }
          else if (command == "online") { hostNetworkEnabled = true; }
          else if (command == "await")
          {
            if (argument != "connected" && argument != "running" && argument != "finished" && argument != "standby" && argument != "drained")
            { throw std::runtime_error("Unknown await condition"); }
            awaiting = argument;
            awaitStarted = now;
          }
          else if (command == "hit" || command == "mode" || command == "targets" || command == "prep" || command == "wait")
          {
            size_t consumed;
            const int value = std::stoi(argument, &consumed);
            if (consumed != argument.size()) { throw std::runtime_error("Invalid integer"); }
            if (command == "hit")
            {
              const auto mode = static_cast<RoundMode>(roundControllerGetRoundMode());
              const bool inMenu = (roundControllerGetState() == MENU);
              const bool validTarget = inMenu
                ? (value >= 0 && value < MAX_TARGETS)
                : scoringRulesShouldRecordTarget(value, roundControllerGetTargetCount(), mode);
              if (!validTarget) { throw std::runtime_error("Target out of range"); }
              onSensorHitIdx(value);
            }
            else if (command == "wait")
            {
              if (value < 0 || value > 60000) { throw std::runtime_error("wait must be 0..60000 milliseconds"); }
              waitStarted = now;
              waitDuration = value;
            }
            else
            {
              if (roundControllerGetState() != STANDBY || held.pin >= 0) { throw std::runtime_error("Settings require Standby"); }
              if (command == "mode" && !roundControllerSetRoundMode(value)) { throw std::runtime_error("mode must be 0 or 2; All Targets was removed"); }
              if (command == "prep" && !roundControllerSetPreparationDelay(value)) { throw std::runtime_error("prep must be 0..30"); }
              if (command == "targets")
              {
                if (value < 1 || value > MAX_TARGETS) { throw std::runtime_error("targets must be 1..5"); }
                roundSettings.targetCount = value;
                networkSendEvent("settings_changed", -1, 0);
              }
            }
          }
          else { throw std::runtime_error("Unknown command: " + command); }
        }
        catch (const std::exception& error)
        {
          if (script.is_open()) { throw; }
          if (pipeMode) { std::cout << "@error " << error.what() << std::endl; }
          std::cerr << "[SIM] " << error.what() << std::endl;
        }
      }
    }
    delay(5);
  }
}
}

int main(int argc, char** argv)
{
  if (argc == 2 && std::string(argv[1]) == "--capabilities")
  {
    std::cout << "EasySteelSimulator/1 pipe outbox pendingRunId" << std::endl;
    return 0;
  }
  int result = 0;
  try { result = run(argc, argv); }
  catch (const std::exception& error) { std::cerr << "[SIM ERROR] " << error.what() << std::endl; result = 1; }
  hostShutdown();
  return result;
}
