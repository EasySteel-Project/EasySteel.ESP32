#include "hw_pins.h"
#include "domain_limits.h"
#include "display.h"
#include "network.h"
#include "web_server.h"
#include <esp_system.h>
#include <cstdio>
#include "round_controller.h"
#include "ui_strings.h"
#include "button.h"
#include "round_loop.h"
#include "hw_context.h"
#include "watchdog.h"
#include <esp_sleep.h>

Button btnStart(BTN_START_PIN);
Button btnStop(BTN_STOP_PIN);
Button btnReset(BTN_RESET_PIN);

static HwButtons buttons{btnStart, btnStop, btnReset};
static RoundLoop roundLoop;

static void heartbeatTick(unsigned long currentMillis)
{
  static unsigned long lastToggle = 0;
  static bool state = false;
  unsigned long interval = roundLoop.isProvisioning() ? LED_BLINK_INTERVAL_MS / 2 : LED_BLINK_INTERVAL_MS;

  if (currentMillis - lastToggle >= interval)
  {
    lastToggle = currentMillis;
    state = !state;
    digitalWrite(LED_BUILTIN, state ? HIGH : LOW);
  }
}

void setup()
{
  Serial.begin(115200);
  Serial.printf("[BOOT] Reset reason: %d\n", static_cast<int>(esp_reset_reason()));
  pinMode(LED_BUILTIN, OUTPUT);

  // Initialize Watchdog Timer (4 seconds, panic reset on timeout)
  watchdogInit(4);

  btnStart.init();
  btnStop.init();
  btnReset.init();

  displayInit();

  static RoundSettings roundSettings;
  roundControllerInit(buttons, roundSettings);

  // Hold Reset button continuously for 2s on boot → reset WiFi credentials (ignore if waking up from deep sleep!)
  if (esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_EXT0)
  {
    constexpr unsigned long BOOT_RESET_HOLD_MS = 2000;
    unsigned long bootCheckStart = millis();
    bool clearWifi = false;

    while (btnReset.isDown())
    {
      watchdogFeed();
      unsigned long currentMillis = millis();
      btnReset.update(currentMillis);

      if (currentMillis - bootCheckStart >= BOOT_RESET_HOLD_MS)
      {
        clearWifi = true;
        break;
      }
      delay(10);
    }

    if (clearWifi)
    {
      displayUpdate(STR_RESET, STR_WIFI_CLEARED);
      Serial.println("Reset button held on boot for 2s - clearing WiFi credentials");
      networkResetCredentials();
      delay(2000);
    }
  }

  // Feed WDT before animation block
  watchdogFeed();

  // Play boot display animation (which triggers fanfare when fully assembled)
  displayShowStartupAnimation();

  // Feed WDT after animation block
  watchdogFeed();

  networkInit(&btnStop);
  roundLoop.setInitialProvisioning(networkIsProvisioning());

  if (!roundLoop.isProvisioning())
  {
    displayUpdate(STR_READY, STR_PRESS_START);
  }
}

void loop()
{
  unsigned long currentMillis = millis();
  watchdogFeed();
  static unsigned long previousLoopUs = micros();
  static unsigned long maximumLoopGapUs = 0;
  static unsigned long lastDiagnosticsAt = 0;
  unsigned long nowUs = micros();
  unsigned long gapUs = nowUs - previousLoopUs;
  previousLoopUs = nowUs;
  if (gapUs > maximumLoopGapUs) { maximumLoopGapUs = gapUs; }
  if (roundControllerIsIdle() && currentMillis - lastDiagnosticsAt >= 60000)
  {
    lastDiagnosticsAt = currentMillis;
    char healthLine[128];
    std::snprintf(healthLine, sizeof(healthLine),
      "[HEALTH] loopGapMaxUs=%lu heap=%u minHeap=%u largest=%u stackFreeBytes=%u\n",
      maximumLoopGapUs, static_cast<unsigned int>(ESP.getFreeHeap()),
      static_cast<unsigned int>(ESP.getMinFreeHeap()), static_cast<unsigned int>(ESP.getMaxAllocHeap()),
      static_cast<unsigned int>(uxTaskGetStackHighWaterMark(nullptr)));
    Serial.print(healthLine);
    maximumLoopGapUs = 0;
  }

  networkTick(currentMillis);
  // Sample physical controls and advance the round using the time after network work.
  currentMillis = millis();

  if (btnStart.update(currentMillis)) {
    Serial.printf("[BUTTON] Start state changed. IsDown: %d (GPIO: %d, PinVal: %d)\n", btnStart.isDown(), BTN_START_PIN, digitalRead(BTN_START_PIN));
  }
  if (btnStop.update(currentMillis)) {
    Serial.printf("[BUTTON] Stop state changed. IsDown: %d (GPIO: %d, PinVal: %d)\n", btnStop.isDown(), BTN_STOP_PIN, digitalRead(BTN_STOP_PIN));
  }
  if (btnReset.update(currentMillis)) {
    Serial.printf("[BUTTON] Reset state changed. IsDown: %d (GPIO: %d, PinVal: %d)\n", btnReset.isDown(), BTN_RESET_PIN, digitalRead(BTN_RESET_PIN));
  }

  heartbeatTick(currentMillis);
  roundLoop.tick(currentMillis, buttons);
}
