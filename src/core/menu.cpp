#include "domain_limits.h"
#include "menu.h"
#include "button.h"
#include "buzzer.h"
#include "display.h"
#include "network.h"
#include "storage.h"
#include "ui_strings.h"
#include "leds.h"
#include "sensor_isr.h"
#include "remote_control.h"
#include "training_result.h"
#include "offline_buffer.h"
#include <WiFi.h>

static Button* btnStart = nullptr;
static Button* btnStop = nullptr;
static Button* btnReset = nullptr;

enum MenuState
{
  MENU_STATE_MAIN_CAT,
  MENU_STATE_TARGET_MENU,
  MENU_STATE_TARGET_COUNT_EDIT,
  MENU_STATE_SETTINGS_SAVE_ERROR,
  MENU_STATE_PREP_DELAY_EDIT,
  MENU_STATE_SCREENSAVER_EDIT,
  MENU_STATE_LANGUAGE_EDIT,
  MENU_STATE_NET_MENU,
  MENU_STATE_DEVICE_PASSWORD,
  MENU_STATE_REMOTE_PAIRING,
  MENU_STATE_WIFI_RESET_CONFIRM,
  MENU_STATE_TEST_MENU,
  MENU_STATE_TEST_SENSORS,
  MENU_STATE_TEST_LEDS_BUZZER,
  MENU_STATE_MAINTENANCE,
  MENU_STATE_OUTBOX_CLEAR_CONFIRM,
  MENU_STATE_INFO
};

static bool menuActive = false;
static bool entryRedrawPending = false;
static MenuState currentState = MENU_STATE_MAIN_CAT;

// Selection indices
static int mainCatIndex = 0;       // 0..7
static int targetSubIndex = 0;     // 0..4
static int netItemIndex = 0;       // 0..12
static int testSelectIndex = 0;    // 0..2

static int editOriginalValue = 0;


// Test execution variables
static unsigned long testTimer = 0;
static int testStep = 0;
static int lastHitTargetIndex = -1;
static bool sensorMatrixHits[MAX_TARGETS] = {false};
static unsigned long resetPressStartTime = 0;
static bool resetWasHeldLong = false;

static constexpr unsigned long HOLD_LONG_PRESS_MS = 1000;
static constexpr int MAIN_CAT_COUNT = 8;
static constexpr int TARGET_SUB_COUNT = 5;
static constexpr int NET_ITEM_COUNT = 13;
static constexpr int TEST_SELECT_COUNT = 3;

// Keep scheduled tones progressing during the existing idle-menu message pause.
static void waitForMenuFeedback(unsigned long durationMs)
{
  const unsigned long startedAt = millis();
  while (millis() - startedAt < durationMs)
  {
    buzzerTick(millis());
    delay(1);
  }
  buzzerTick(millis());
}


static void saveSettings(const RoundSettings& settings)
{
  storageSaveScreensaverTimeout(settings.screensaverTimeout);
  storageSavePreparationDelay(settings.preparationDelay);
  storageSaveLanguage(static_cast<int>(settings.language));
}

void menuInit(HwButtons& buttons)
{
  btnStart = &buttons.start;
  btnStop = &buttons.stop;
  btnReset = &buttons.reset;
}

void menuEnter(unsigned long currentMillis)
{
  // The entry chord must not become a navigation or exit action inside the menu.
  btnStop->consumeCurrentPress();
  btnReset->consumeCurrentPress();
  resetWasHeldLong = false;
  menuActive = true;
  // Standby replaced the previous menu image even if the selection is unchanged.
  entryRedrawPending = true;
  currentState = MENU_STATE_MAIN_CAT;
  mainCatIndex = 0;
  targetSubIndex = 0;
  netItemIndex = 0;
  testSelectIndex = 0;
  buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
}

static void stopRunningTest()
{
  ledsReset();
  sensorIsrSetTestMode(false);
  sensorIsrDisable();
  sensorIsrSetRunning(false);
  lastHitTargetIndex = -1;
  for (int i = 0; i < MAX_TARGETS; i++)
  {
    sensorMatrixHits[i] = false;
  }
}

static void menuUpdateDisplay(const RoundSettings& settings, unsigned long uptimeSec)
{
  switch (currentState)
  {
  case MENU_STATE_MAIN_CAT:
  {
    const char *mainItems[MAIN_CAT_COUNT] = {
      STR_MODE_REACTION,
      STR_CAT_TARGETS,
      STR_CAT_PHONE_TRAINING,
      STR_CAT_NETWORK,
      STR_CAT_TEST,
      STR_CAT_MAINTENANCE,
      STR_CAT_INFO,
      STR_CAT_EXIT
    };
    char title[24];
    snprintf(title, sizeof(title), STR_MENU_TITLE_MAIN, mainCatIndex + 1, MAIN_CAT_COUNT);
    displayUpdateMenuList(title, mainItems, MAIN_CAT_COUNT, mainCatIndex, STR_FOOTER_NAV);
    break;
  }

  case MENU_STATE_TARGET_MENU:
  {
    const char *targetItems[TARGET_SUB_COUNT] = {
      STR_TARGET_COUNT,
      STR_PREP_DELAY,
      STR_SCREENSAVER,
      STR_LANGUAGE,
      STR_BACK
    };
    char title[24];
    snprintf(title, sizeof(title), STR_MENU_TITLE_TARGETS, targetSubIndex + 1, TARGET_SUB_COUNT);
    displayUpdateMenuList(title, targetItems, TARGET_SUB_COUNT, targetSubIndex, STR_FOOTER_NAV);
    break;
  }

  case MENU_STATE_TARGET_COUNT_EDIT:
  {
    char valStr[16];
    snprintf(valStr, sizeof(valStr), STR_VALUE_INT_FORMAT, settings.targetCount);
    displayUpdateValueEdit(STR_TITLE_TARGET_COUNT, STR_PARAM_TARGET_COUNT, valStr, STR_EDIT_CANCEL, STR_FOOTER_EDIT);
    break;
  }

  case MENU_STATE_SETTINGS_SAVE_ERROR:
    displayUpdateConfirmation(STR_OUTBOX_STORAGE_ERROR, "", "", STR_FOOTER_BACK);
    break;

  case MENU_STATE_PREP_DELAY_EDIT:
  {
    char valStr[16];
    if (settings.preparationDelay == 0)
    {
      snprintf(valStr, sizeof(valStr), STR_VALUE_TEXT_FORMAT, STR_TIMEOUT_OFF);
    }
    else
    {
      snprintf(valStr, sizeof(valStr), STR_VALUE_SECONDS_FORMAT, settings.preparationDelay);
    }
    displayUpdateValueEdit(STR_TITLE_PREP_DELAY, STR_PARAM_PREP_DELAY, valStr, STR_EDIT_CANCEL, STR_FOOTER_EDIT);
    break;
  }

  case MENU_STATE_SCREENSAVER_EDIT:
  {
    char valStr[16];
    if (settings.screensaverTimeout == 0)
    {
      snprintf(valStr, sizeof(valStr), STR_VALUE_TEXT_FORMAT, STR_TIMEOUT_OFF);
    }
    else
    {
      snprintf(valStr, sizeof(valStr), STR_VALUE_MINUTES_FORMAT, settings.screensaverTimeout);
    }
    displayUpdateValueEdit(STR_TITLE_SCREENSAVER, STR_PARAM_SCREENSAVER, valStr, STR_EDIT_CANCEL, STR_FOOTER_EDIT);
    break;
  }

  case MENU_STATE_LANGUAGE_EDIT:
  {
    const char *langStr = (settings.language == Language::EN) ? STR_LANG_EN : STR_LANG_DE;
    char valStr[16];
    snprintf(valStr, sizeof(valStr), STR_VALUE_TEXT_FORMAT, langStr);
    displayUpdateValueEdit(STR_TITLE_LANGUAGE, STR_PARAM_LANGUAGE, valStr, STR_EDIT_CANCEL, STR_FOOTER_EDIT);
    break;
  }


  case MENU_STATE_NET_MENU:
  {
    char lineStatus[24];
    if (networkIsProvisioning())
    {
      snprintf(lineStatus, sizeof(lineStatus), STR_NETWORK_STATUS_FORMAT, STR_STATUS_AP);
    }
    else if (networkIsWiFiConnected())
    {
      snprintf(lineStatus, sizeof(lineStatus), STR_NETWORK_STATUS_FORMAT, STR_STATUS_CONNECTED);
    }
    else
    {
      snprintf(lineStatus, sizeof(lineStatus), STR_NETWORK_STATUS_FORMAT, STR_STATUS_DISCONNECTED);
    }

    char lineSsid[24];
    String ssid = networkGetSSID();
    snprintf(lineSsid, sizeof(lineSsid), STR_NETWORK_SSID_FORMAT, ssid.c_str());

    char lineIp[24];
    String ip = networkGetLocalIP();
    snprintf(lineIp, sizeof(lineIp), STR_NETWORK_IP_FORMAT, ip.c_str());

    char lineServer[24];
    String serverIp = networkGetServerIP();
    snprintf(lineServer, sizeof(lineServer), STR_NETWORK_SERVER_FORMAT, serverIp.c_str());

    char linePort[24];
    uint16_t port = networkGetTCPPort();
    snprintf(linePort, sizeof(linePort), STR_NETWORK_PORT_FORMAT, port);

    char lineName[24];
    String name = networkGetDeviceName();
    snprintf(lineName, sizeof(lineName), STR_NETWORK_NAME_FORMAT, name.c_str());

    char lineId[24];
    String id = networkGetDeviceID();
    snprintf(lineId, sizeof(lineId), STR_NETWORK_ID_FORMAT, id.c_str());

    char lineConnect[24];
    snprintf(lineConnect, sizeof(lineConnect), STR_MENU_ACTION_FORMAT, STR_ACTION_WIFI_CONNECT);

    char lineAp[24];
    snprintf(lineAp, sizeof(lineAp), STR_MENU_ACTION_FORMAT, STR_ACTION_AP_MODE);

    char lineWps[24];
    snprintf(lineWps, sizeof(lineWps), STR_MENU_ACTION_FORMAT, STR_ACTION_WPS);

    char lineReset[24];
    snprintf(lineReset, sizeof(lineReset), STR_MENU_ACTION_FORMAT, STR_ACTION_WIFI_RESET);

    const char *netItems[NET_ITEM_COUNT] = {
      lineStatus,
      lineSsid,
      lineIp,
      lineServer,
      linePort,
      lineName,
      lineId,
      lineConnect,
      lineAp,
      lineWps,
      lineReset,
      STR_WEB_PASSWORD,
      STR_BACK
    };

    char title[24];
    snprintf(title, sizeof(title), STR_MENU_TITLE_NETWORK, netItemIndex + 1, NET_ITEM_COUNT);
    const char *footer = (netItemIndex >= 7 && netItemIndex <= 10) ? STR_FOOTER_NAV_RUN : STR_FOOTER_NAV;
    displayUpdateMenuList(title, netItems, NET_ITEM_COUNT, netItemIndex, footer);
    break;
  }

  case MENU_STATE_REMOTE_PAIRING:
  {
    char pinValue[16];
    snprintf(pinValue, sizeof(pinValue), STR_VALUE_TEXT_FORMAT, remoteControlGetPairingPin());
    displayUpdateValueEdit(
      STR_REMOTE_PAIRING_TITLE,
      STR_REMOTE_PAIRING_PIN,
      pinValue,
      STR_REMOTE_PAIRING_HINT,
      STR_FOOTER_BACK);
    break;
  }

  case MENU_STATE_DEVICE_PASSWORD:
    displayUpdateConfirmation(STR_WEB_PASSWORD, networkGetDevicePassword().c_str(), "", STR_FOOTER_BACK);
    break;

  case MENU_STATE_WIFI_RESET_CONFIRM:
    displayUpdateConfirmation(STR_CONFIRM_WIFI_TITLE, STR_CONFIRM_WIFI_LINE1, STR_CONFIRM_WIFI_LINE2, STR_FOOTER_CONFIRM);
    break;

  case MENU_STATE_MAINTENANCE:
    displayUpdateConfirmation(STR_CAT_MAINTENANCE, STR_TEST_CLEAR_OUTBOX, STR_EDIT_CANCEL, STR_MAINTENANCE_OPEN);
    break;

  case MENU_STATE_OUTBOX_CLEAR_CONFIRM:
  {
    char line1[24];
    snprintf(line1, sizeof(line1), STR_CONFIRM_CLEAR_OUTBOX_LINE1,
             static_cast<unsigned int>(offlineBufferGetCount()));
    displayUpdateConfirmation(STR_CONFIRM_CLEAR_OUTBOX_TITLE, line1, STR_CONFIRM_CLEAR_OUTBOX_LINE2, STR_FOOTER_CONFIRM);
    break;
  }

  case MENU_STATE_TEST_MENU:
  {
    char test1[24];
    snprintf(test1, sizeof(test1), "1. %s", STR_TEST_SENSORS);
    char test2[24];
    snprintf(test2, sizeof(test2), "2. %s", STR_TEST_LEDS_BUZZER);
    const char *testItems[TEST_SELECT_COUNT] = {
      test1,
      test2,
      STR_BACK
    };
    char title[24];
    snprintf(title, sizeof(title), STR_MENU_TITLE_TESTS, testSelectIndex + 1, TEST_SELECT_COUNT);
    displayUpdateMenuList(title, testItems, TEST_SELECT_COUNT, testSelectIndex, STR_FOOTER_NAV);
    break;
  }

  case MENU_STATE_TEST_SENSORS:
    displayUpdateSensorMatrix(sensorMatrixHits, lastHitTargetIndex);
    break;

  case MENU_STATE_TEST_LEDS_BUZZER:
    displayUpdateValueEdit(STR_TITLE_LED_BUZZER, STR_PARAM_LED_BUZZER, STR_HINT_LED_BUZZER, nullptr, STR_FOOTER_BACK);
    break;

  case MENU_STATE_INFO:
  {
    displayUpdateDeviceInfo(STR_FIRMWARE_VER, networkGetDeviceName().c_str(), networkGetLocalIP().c_str(), WiFi.macAddress().c_str(), uptimeSec);
    break;
  }
  }
}

bool menuTick(unsigned long currentMillis, RoundSettings& settings, void (*clearMatchSession)())
{
  if (!menuActive)
    return false;

  bool displayNeedsUpdate = entryRedrawPending;
  entryRedrawPending = false;

  if (currentState == MENU_STATE_REMOTE_PAIRING)
  {
    RemoteControlState remoteState = remoteControlGetState();
    if (remoteState == RemoteControlState::Paired)
    {
      buzzerPlay(BuzzerPattern::Confirm, currentMillis);
      menuActive = false;
      return false;
    }
    if (remoteState != RemoteControlState::Pairing)
    {
      // Inputs from the pairing screen must not act on the main menu.
      btnStart->consumeCurrentPress();
      btnStop->consumeCurrentPress();
      btnReset->consumeCurrentPress();
      currentState = MENU_STATE_MAIN_CAT;
      displayNeedsUpdate = true;
    }
  }

  bool startPressed = btnStart->wasPressed();
  bool stopPressed = btnStop->wasPressed();

  // Handle RESET button long press vs short press on release
  bool resetShortPress = false;
  bool resetLongPress = false;

  if (btnReset->wasPressed())
  {
    resetPressStartTime = currentMillis;
    resetWasHeldLong = false;
  }

  if (btnReset->isHeldFor(HOLD_LONG_PRESS_MS, currentMillis) && !resetWasHeldLong)
  {
    resetWasHeldLong = true;
    resetLongPress = true;
    buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
  }

  if (btnReset->wasReleased())
  {
    if (!resetWasHeldLong)
    {
      resetShortPress = true;
    }
  }

  // --- Long Press Navigation (Back / Parent Menu / Exit) ---
  if (resetLongPress)
  {
    if (currentState == MENU_STATE_TEST_SENSORS || currentState == MENU_STATE_TEST_LEDS_BUZZER)
    {
      stopRunningTest();
      currentState = MENU_STATE_TEST_MENU;
      displayNeedsUpdate = true;
    }
    else if (currentState == MENU_STATE_TARGET_COUNT_EDIT ||
             currentState == MENU_STATE_PREP_DELAY_EDIT ||
             currentState == MENU_STATE_SCREENSAVER_EDIT ||
             currentState == MENU_STATE_LANGUAGE_EDIT)
    {
      // Restore the value captured on entry, including the language preview.
      switch (currentState)
      {
      case MENU_STATE_TARGET_COUNT_EDIT: settings.targetCount = editOriginalValue; break;
      case MENU_STATE_PREP_DELAY_EDIT: settings.preparationDelay = editOriginalValue; break;
      case MENU_STATE_SCREENSAVER_EDIT: settings.screensaverTimeout = editOriginalValue; break;
      case MENU_STATE_LANGUAGE_EDIT: settings.language = static_cast<Language>(editOriginalValue); i18nSetLanguage(settings.language); break;
      default: break;
      }
      currentState = MENU_STATE_TARGET_MENU;
      displayNeedsUpdate = true;
    }
    else if (currentState == MENU_STATE_SETTINGS_SAVE_ERROR)
    {
      currentState = MENU_STATE_TARGET_MENU;
      displayNeedsUpdate = true;
    }
    else if (currentState == MENU_STATE_REMOTE_PAIRING)
    {
      remoteControlDisable();
      currentState = MENU_STATE_MAIN_CAT;
      displayNeedsUpdate = true;
    }
    else if (currentState == MENU_STATE_TARGET_MENU ||
             currentState == MENU_STATE_NET_MENU ||
             currentState == MENU_STATE_TEST_MENU ||
             currentState == MENU_STATE_INFO || currentState == MENU_STATE_MAINTENANCE)
    {
      currentState = MENU_STATE_MAIN_CAT;
      displayNeedsUpdate = true;
    }
    else if (currentState == MENU_STATE_WIFI_RESET_CONFIRM || currentState == MENU_STATE_DEVICE_PASSWORD)
    {
      currentState = MENU_STATE_NET_MENU;
      displayNeedsUpdate = true;
    }
    else if (currentState == MENU_STATE_OUTBOX_CLEAR_CONFIRM)
    {
      currentState = MENU_STATE_MAINTENANCE;
      displayNeedsUpdate = true;
    }
    else if (currentState == MENU_STATE_MAIN_CAT)
    {
      // Exit menu and persist all settings
      saveSettings(settings);
      buzzerPlay(BuzzerPattern::Confirm, currentMillis);
      menuActive = false;
      networkSendEvent("settings_changed", -1, 0);
      return false;
    }
  }

  // --- State Machine ---
  if (!resetLongPress)
  {
    switch (currentState)
    {
    case MENU_STATE_MAIN_CAT:
      if (startPressed)
      {
        mainCatIndex = (mainCatIndex - 1 + MAIN_CAT_COUNT) % MAIN_CAT_COUNT;
        buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
        displayNeedsUpdate = true;
      }
      if (stopPressed)
      {
        mainCatIndex = (mainCatIndex + 1) % MAIN_CAT_COUNT;
        buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
        displayNeedsUpdate = true;
      }
      if (resetShortPress)
      {
        buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
        switch (mainCatIndex)
        {
        case 0:
          settings.mode = RoundMode::ReactionDrill;
          menuActive = false;
          return false;
        case 1: currentState = MENU_STATE_TARGET_MENU; targetSubIndex = 0; break;
        case 2:
          if (remoteControlGetState() == RemoteControlState::Paired)
          {
            remoteControlDisable();
          }
          else if (networkIsWiFiConnected() && remoteControlBeginPairing(currentMillis))
          {
            trainingResultReset();
            buzzerPlay(BuzzerPattern::Confirm, currentMillis);
            currentState = MENU_STATE_REMOTE_PAIRING;
          }
          else
          {
            buzzerPlay(BuzzerPattern::DoubleShort, currentMillis);
          }
          break;
        case 3: currentState = MENU_STATE_NET_MENU; netItemIndex = 0; break;
        case 4: currentState = MENU_STATE_TEST_MENU; testSelectIndex = 0; break;
        case 5: currentState = MENU_STATE_MAINTENANCE; break;
        case 6: currentState = MENU_STATE_INFO; break;
        case 7:
          // Exit menu and persist all settings
          saveSettings(settings);
          buzzerPlay(BuzzerPattern::Confirm, currentMillis);
          menuActive = false;
          networkSendEvent("settings_changed", -1, 0);
          return false;
        }
        displayNeedsUpdate = true;
      }
      break;

    case MENU_STATE_TARGET_MENU:
      if (startPressed)
      {
        targetSubIndex = (targetSubIndex - 1 + TARGET_SUB_COUNT) % TARGET_SUB_COUNT;
        buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
        displayNeedsUpdate = true;
      }
      if (stopPressed)
      {
        targetSubIndex = (targetSubIndex + 1) % TARGET_SUB_COUNT;
        buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
        displayNeedsUpdate = true;
      }
      if (resetShortPress)
      {
        buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
        switch (targetSubIndex)
        {
        case 0: editOriginalValue = settings.targetCount; currentState = MENU_STATE_TARGET_COUNT_EDIT; break;
        case 1: editOriginalValue = settings.preparationDelay; currentState = MENU_STATE_PREP_DELAY_EDIT; break;
        case 2: editOriginalValue = settings.screensaverTimeout; currentState = MENU_STATE_SCREENSAVER_EDIT; break;
        case 3: editOriginalValue = static_cast<int>(settings.language); currentState = MENU_STATE_LANGUAGE_EDIT; break;
        case 4: currentState = MENU_STATE_MAIN_CAT; break;
        }
        displayNeedsUpdate = true;
      }
      break;

    case MENU_STATE_TARGET_COUNT_EDIT:
      if (startPressed && settings.targetCount < MAX_TARGETS)
      {
        settings.targetCount++;
        buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
        displayNeedsUpdate = true;
      }
      if (stopPressed && settings.targetCount > 1)
      {
        settings.targetCount--;
        buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
        displayNeedsUpdate = true;
      }
      if (resetShortPress)
      {
        if (storageSaveTargetCount(settings.targetCount))
        {
          buzzerPlay(BuzzerPattern::Confirm, currentMillis);
          currentState = MENU_STATE_TARGET_MENU;
        }
        else
        {
          settings.targetCount = editOriginalValue;
          currentState = MENU_STATE_SETTINGS_SAVE_ERROR;
        }
        displayNeedsUpdate = true;
      }
      break;

    case MENU_STATE_SETTINGS_SAVE_ERROR:
      if (resetShortPress)
      {
        currentState = MENU_STATE_TARGET_MENU;
        displayNeedsUpdate = true;
      }
      break;

    case MENU_STATE_PREP_DELAY_EDIT:
    {
      constexpr int options[14] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 12, 15, 20, 30};
      int curIdx = 0;
      for (int i = 0; i < 14; i++)
      {
        if (options[i] == settings.preparationDelay)
        {
          curIdx = i;
          break;
        }
        if (options[i] < settings.preparationDelay)
        {
          curIdx = i;
        }
      }
      if (startPressed)
      {
        curIdx = (curIdx + 1) % 14;
        settings.preparationDelay = options[curIdx];
        buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
        displayNeedsUpdate = true;
      }
      if (stopPressed)
      {
        curIdx = (curIdx - 1 + 14) % 14;
        settings.preparationDelay = options[curIdx];
        buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
        displayNeedsUpdate = true;
      }
      if (resetShortPress)
      {
        if (storageSavePreparationDelay(settings.preparationDelay))
        {
          buzzerPlay(BuzzerPattern::Confirm, currentMillis);
          currentState = MENU_STATE_TARGET_MENU;
        }
        else
        {
          settings.preparationDelay = editOriginalValue;
          currentState = MENU_STATE_SETTINGS_SAVE_ERROR;
        }
        displayNeedsUpdate = true;
      }
      break;
    }


    case MENU_STATE_SCREENSAVER_EDIT:
    {
      constexpr int options[5] = {0, 2, 5, 15, 30};
      int curIdx = 2;
      for (int i = 0; i < 5; i++)
      {
        if (options[i] == settings.screensaverTimeout)
        {
          curIdx = i;
          break;
        }
      }
      if (startPressed)
      {
        curIdx = (curIdx + 1) % 5;
        settings.screensaverTimeout = options[curIdx];
        buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
        displayNeedsUpdate = true;
      }
      if (stopPressed)
      {
        curIdx = (curIdx - 1 + 5) % 5;
        settings.screensaverTimeout = options[curIdx];
        buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
        displayNeedsUpdate = true;
      }
      if (resetShortPress)
      {
        if (storageSaveScreensaverTimeout(settings.screensaverTimeout))
        {
          buzzerPlay(BuzzerPattern::Confirm, currentMillis);
          currentState = MENU_STATE_TARGET_MENU;
        }
        else
        {
          settings.screensaverTimeout = editOriginalValue;
          currentState = MENU_STATE_SETTINGS_SAVE_ERROR;
        }
        displayNeedsUpdate = true;
      }
      break;
    }

    case MENU_STATE_LANGUAGE_EDIT:
      if (startPressed || stopPressed)
      {
        settings.language = (settings.language == Language::DE) ? Language::EN : Language::DE;
        i18nSetLanguage(settings.language);
        buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
        displayNeedsUpdate = true;
      }
      if (resetShortPress)
      {
        if (storageSaveLanguage(static_cast<int>(settings.language)))
        {
          buzzerPlay(BuzzerPattern::Confirm, currentMillis);
          currentState = MENU_STATE_TARGET_MENU;
        }
        else
        {
          settings.language = static_cast<Language>(editOriginalValue);
          i18nSetLanguage(settings.language);
          currentState = MENU_STATE_SETTINGS_SAVE_ERROR;
        }
        displayNeedsUpdate = true;
      }
      break;


    case MENU_STATE_NET_MENU:
      if (startPressed)
      {
        netItemIndex = (netItemIndex - 1 + NET_ITEM_COUNT) % NET_ITEM_COUNT;
        buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
        displayNeedsUpdate = true;
      }
      if (stopPressed)
      {
        netItemIndex = (netItemIndex + 1) % NET_ITEM_COUNT;
        buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
        displayNeedsUpdate = true;
      }
      if (resetShortPress)
      {
        if (netItemIndex == 7) // WLAN verbinden
        {
          buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
          displayUpdate(STR_CONNECTING, STR_CANCEL_HINT);
          bool ok = networkReconnectWiFi(btnStop);
          if (ok)
          {
            displayUpdate(STR_WLAN_OK, STR_STATUS_CONNECTED);
            buzzerPlay(BuzzerPattern::Confirm, millis());
            waitForMenuFeedback(1000);
          }
          else
          {
            buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
            displayUpdate(STR_WLAN_ERROR, STR_CONNECT_FAILED);
            waitForMenuFeedback(1000);
          }
          displayNeedsUpdate = true;
        }
        else if (netItemIndex == 8) // WLAN Setup (AP)
        {
          networkStartAPMode();
          buzzerPlay(BuzzerPattern::Confirm, millis());
          menuActive = false;
          return false;
        }
        else if (netItemIndex == 9) // WPS Starten
        {
          networkStartWPS();
          buzzerPlay(BuzzerPattern::Confirm, millis());
          menuActive = false;
          return false;
        }
        else if (netItemIndex == 10) // WLAN loeschen
        {
          buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
          currentState = MENU_STATE_WIFI_RESET_CONFIRM;
          displayNeedsUpdate = true;
        }
        else if (netItemIndex == 11)
        {
          currentState = MENU_STATE_DEVICE_PASSWORD;
          displayNeedsUpdate = true;
        }
        else if (netItemIndex == 12) // Back
        {
          buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
          currentState = MENU_STATE_MAIN_CAT;
          displayNeedsUpdate = true;
        }
        else
        {
          buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
        }
      }
      break;

    case MENU_STATE_REMOTE_PAIRING:
      if (resetShortPress)
      {
        remoteControlDisable();
        buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
        currentState = MENU_STATE_MAIN_CAT;
        displayNeedsUpdate = true;
      }
      break;

    case MENU_STATE_DEVICE_PASSWORD:
      if (resetShortPress)
      {
        buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
        currentState = MENU_STATE_NET_MENU;
        displayNeedsUpdate = true;
      }
      break;

    case MENU_STATE_WIFI_RESET_CONFIRM:
      if (startPressed) // JA
      {
        displayUpdate(STR_RESET, STR_WIFI_CLEARED);
        networkResetCredentials();
        buzzerPlay(BuzzerPattern::Confirm, millis());
        waitForMenuFeedback(1000);
        ESP.restart();
      }
      if (stopPressed || resetShortPress) // NEIN
      {
        buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
        currentState = MENU_STATE_NET_MENU;
        displayNeedsUpdate = true;
      }
      break;

    case MENU_STATE_TEST_MENU:
      if (startPressed)
      {
        testSelectIndex = (testSelectIndex - 1 + TEST_SELECT_COUNT) % TEST_SELECT_COUNT;
        buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
        displayNeedsUpdate = true;
      }
      if (stopPressed)
      {
        testSelectIndex = (testSelectIndex + 1) % TEST_SELECT_COUNT;
        buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
        displayNeedsUpdate = true;
      }
      if (resetShortPress)
      {
        buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
        switch (testSelectIndex)
        {
        case 0: // Sensor Live Matrix
          currentState = MENU_STATE_TEST_SENSORS;
          for (int i = 0; i < MAX_TARGETS; i++)
          {
            sensorMatrixHits[i] = false;
          }
          lastHitTargetIndex = -1;
          sensorIsrReset();
          sensorIsrSetTestMode(true);
          sensorIsrEnable(true);
          sensorIsrSetRunning(true);
          ledsReset();
          break;

        case 1: // LED & Buzzer Test
          currentState = MENU_STATE_TEST_LEDS_BUZZER;
          testTimer = currentMillis;
          testStep = 0;
          ledsReset();
          break;

        case 2: // Back
          currentState = MENU_STATE_MAIN_CAT;
          break;
        }
        displayNeedsUpdate = true;
      }
      break;

    case MENU_STATE_MAINTENANCE:
      if (resetShortPress)
      {
        currentState = MENU_STATE_OUTBOX_CLEAR_CONFIRM;
        displayNeedsUpdate = true;
      }
      break;

    case MENU_STATE_OUTBOX_CLEAR_CONFIRM:
      if (startPressed) // JA
      {
        if (!networkClearOutbox())
        {
          displayUpdateConfirmation(STR_OUTBOX_STORAGE_ERROR, STR_OUTBOX_SERVICE, STR_OUTBOX_BLOCKED, STR_EDIT_CANCEL);
          break;
        }
        clearMatchSession();
        buzzerPlay(BuzzerPattern::Confirm, currentMillis);
        currentState = MENU_STATE_MAINTENANCE;
        displayNeedsUpdate = true;
      }
      if (stopPressed || resetShortPress) // NEIN
      {
        buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
        currentState = MENU_STATE_MAINTENANCE;
        displayNeedsUpdate = true;
      }
      break;

    case MENU_STATE_TEST_SENSORS:
      if (resetShortPress)
      {
        // Short press on reset in sensor matrix clears the matrix hits
        for (int i = 0; i < MAX_TARGETS; i++)
        {
          sensorMatrixHits[i] = false;
        }
        lastHitTargetIndex = -1;
        ledsReset();
        buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
        displayNeedsUpdate = true;
      }
      else
      {
        int targetIndex = -1;
        unsigned long hitTime = 0;
        while (sensorIsrPopNextHit(targetIndex, hitTime))
        {
          lastHitTargetIndex = targetIndex;
          sensorMatrixHits[targetIndex] = true;
          ledTargetSet(targetIndex, true);
          buzzerPlay(BuzzerPattern::SingleShort, currentMillis);
          displayNeedsUpdate = true;
        }
      }
      break;

    case MENU_STATE_TEST_LEDS_BUZZER:
      if (resetShortPress)
      {
        stopRunningTest();
        buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
        currentState = MENU_STATE_TEST_MENU;
        displayNeedsUpdate = true;
      }
      else
      {
        if (startPressed || stopPressed)
        {
          buzzerPlay(BuzzerPattern::SingleShort, currentMillis);
        }

        if (currentMillis - testTimer >= 300)
        {
          testTimer = currentMillis;
          testStep = (testStep + 1) % 6;
          for (int t = 0; t < MAX_TARGETS; t++)
          {
            ledTargetSet(t, t == testStep);
          }
          ledRedSet(testStep == 5);
        }
      }
      break;

    case MENU_STATE_INFO:
      if (resetShortPress)
      {
        buzzerPlay(BuzzerPattern::MenuClick, currentMillis);
        currentState = MENU_STATE_MAIN_CAT;
        displayNeedsUpdate = true;
      }
      break;
    }
  }

  static MenuState lastState = (MenuState)-1;
  static int lastMainCat = -1;
  static int lastTargetSub = -1;
  static int lastNetItem = -1;
  static int lastTestSelect = -1;
  static int lastTargetCount = -1;
  static int lastScreensaverTimeout = -1;
  static unsigned long lastRenderSecond = 0;
  const unsigned long uptimeSec = currentMillis / 1000UL;
  const bool refreshEachSecond = currentState == MENU_STATE_INFO || currentState == MENU_STATE_NET_MENU;

  if (displayNeedsUpdate || currentState != lastState ||
      (refreshEachSecond && uptimeSec != lastRenderSecond) ||
      (currentState == MENU_STATE_MAIN_CAT && mainCatIndex != lastMainCat) ||
      (currentState == MENU_STATE_TARGET_MENU && targetSubIndex != lastTargetSub) ||
      (currentState == MENU_STATE_TARGET_COUNT_EDIT && settings.targetCount != lastTargetCount) ||
      (currentState == MENU_STATE_SCREENSAVER_EDIT && settings.screensaverTimeout != lastScreensaverTimeout) ||
      (currentState == MENU_STATE_NET_MENU && netItemIndex != lastNetItem) ||
      (currentState == MENU_STATE_TEST_MENU && testSelectIndex != lastTestSelect))
  {
    lastState = currentState;
    lastMainCat = mainCatIndex;
    lastTargetSub = targetSubIndex;
    lastTargetCount = settings.targetCount;
    lastScreensaverTimeout = settings.screensaverTimeout;
    lastNetItem = netItemIndex;
    lastTestSelect = testSelectIndex;
    lastRenderSecond = uptimeSec;
    menuUpdateDisplay(settings, uptimeSec);
  }



  return true;
}
