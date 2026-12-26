// Wifi-afstandsbediening (Seeed XIAO ESP32-S3)
//
//  v0.5.0: nieuw scherm, bevestiging van elke opdracht, sterkste access point,
//          beveiligd instelnetwerk met QR-code, webpagina met code
//  v0.4.x: apparaten, timers, infopagina's, muziek
//  v0.3.0: deep sleep, klok, instelmodus, OTA

#include <Arduino.h>
#include <esp_sleep.h>
#include "remote_actions.h"
#include "remote_clock.h"
#include "remote_devices.h"
#include "remote_ha.h"
#include "remote_hw.h"
#include "remote_power.h"
#include "remote_settings.h"
#include "remote_sleep.h"
#include "remote_state.h"
#include "remote_ui.h"
#include "remote_version.h"
#include "remote_web.h"
#include "remote_wlan.h"

RuntimeState rt;

static const uint16_t SETUP_COMBO = (1u << KEY_F1) | (1u << KEY_F2);
static const uint16_t SETTINGS_COMBO = (1u << KEY_F3) | (1u << KEY_F4);
static const uint32_t SETUP_HOLD_MS = 3000;
static const uint32_t SETUP_MAX_MS = 600000;       // koppelen: na 10 min zonder gebruik stoppen
static const uint32_t CONNECT_MS = 12000;          // zo lang tonen we "bezig met verbinden"
static const float BATTERY_EMPTY_V = 3.25f;

static uint32_t awakeSince = 0;

static void readBattery() {
  rt.vbat = hwBatteryVolts();
  rt.batPct = hwBatteryPercent(rt.vbat);
}

// Onder 2,5 V is er geen accu aangesloten (alleen USB); dan niet ingrijpen.
static bool batteryEmpty() { return rt.vbat > 2.5f && rt.vbat < BATTERY_EMPTY_V; }

static void goToSleep() {
  haDisconnect();
  delay(50);
  devicesSaveRtc();
  rtcCache.sleepCount++;
  sleepEnter();
}

// Elke 6 uur: accu melden en weer slapen. Het scherm blijft uit.
static void handleTimerWake() {
  Serial.println("Timer-wake: accu melden");
  if (batteryEmpty()) sleepEnter();
  haBegin();
  wlanBegin(true);
  uint32_t t0 = millis();
  while (!haConnected() && millis() - t0 < 12000) {
    wlanLoop();
    haLoop();
    delay(10);
  }
  if (haConnected()) {
    haPublishState();
    // Meteen de laatste lampstanden ophalen voor de volgende keer.
    t0 = millis();
    while (!statesFresh && millis() - t0 < 1000) {
      haLoop();
      delay(10);
    }
  }
  goToSleep();
}

void setup() {
  uint32_t causes = esp_sleep_get_wakeup_causes();
  bool byTimer = (causes & (1u << ESP_SLEEP_WAKEUP_TIMER)) && !(causes & (1u << ESP_SLEEP_WAKEUP_EXT1));
  bool byKey = sleepIsWakeFromSleep();

  Serial.begin(115200);
  sleepBegin();
  // Knop bleef ingedrukt bij het inslapen: kijken of hij al los is en weer slapen.
  if (byTimer && sleepRetryPending()) sleepEnter();

  if (!byTimer) hwKeysBegin(byKey);   // zo vroeg mogelijk, anders mist hij een korte druk
  Serial.printf("\n=== Wifi-afstandsbediening %s (%s) ===\n", FW_VERSION, deviceId().c_str());

  clockEarly();
  settingsLoad();
  powerLoad();
  devicesLoadNvs();
  devicesLoadRtc();
  readBattery();
  if (byTimer) handleTimerWake();     // keert niet terug

  hwDisplayBegin();
  uiBegin();
  if (batteryEmpty()) {
    uiMessage("Accu is leeg", "Sluit de USB-lader aan");
    delay(3000);
    sleepEnter();
  }
  rt.setupMode = !settingsHasWifi();
  awakeSince = millis();
  uiDraw();                           // meteen de laatst bekende standen

  haBegin();
  wlanBegin(byKey);
  webBegin();
  clockBegin();
  sleepResetIdle();
  if (rt.batPct < 15 && rt.vbat > 2.5f) uiToast("Accu bijna leeg");
}

static void handleCombos(uint32_t now) {
  uint16_t down = hwKeysDown();
  if (down) sleepResetIdle();

  static bool settingsDone = false;
  if ((down & SETTINGS_COMBO) == SETTINGS_COMBO) {
    if (!settingsDone) uiToggleSettings();
    settingsDone = true;
  } else if (!(down & SETTINGS_COMBO)) settingsDone = false;

  static uint32_t since = 0;
  static bool done = false;
  if (down != SETUP_COMBO) {
    since = 0;
    done = false;
    return;
  }
  if (!since) since = now;
  if (done || now - since < SETUP_HOLD_MS) return;
  done = true;
  if (rt.setupMode && settingsHasWifi()) {      // nog een keer: koppelen stoppen
    rt.setupMode = false;
    wlanStopSetup();
  } else {
    rt.setupMode = true;
    wlanStartSetup();
  }
}

void loop() {
  uint32_t now = millis();

  wlanLoop();
  webLoop();
  haLoop();

  KeyEvent ev;
  bool dirty = false;
  while (hwPollKeys(ev)) {
    if (ev.type == Press::Short || ev.type == Press::Long) {
      rt.lastKey = keyName(ev.key);
      haPublishKey(ev.key, ev.type);
    }
    uiHandleKey(ev.key, ev.type);
    sleepResetIdle();
    dirty = true;
  }
  handleCombos(now);
  actLoop();

  bool online = haConnected();
  rt.connecting = !online && settingsHasWifi() && settingsHasMqtt() && now - awakeSince < CONNECT_MS;

  // Verbonden: de processor mag rustig aan doen, dat scheelt stroom.
  static bool slow = false;
  if (online && !slow) slow = setCpuFrequencyMhz(80);

  static uint32_t tBat = 0, tPub = 0;
  if (now - tBat >= 2000) {
    tBat = now;
    readBattery();
  }
  if (online && now - tPub >= 60000) {
    tPub = now;
    haPublishState();
  }

  static uint32_t tDraw = 0;
  if (dirty || now - tDraw >= (uiAnimating() ? 60u : 250u)) {
    tDraw = now;
    uiDraw();
  }

  // Slapen als er niets meer gebeurt. Tijdens het koppelen blijft hij langer aan.
  uint32_t idle = sleepIdleMs();
  uint32_t limit = rt.setupMode ? SETUP_MAX_MS : powerTimeoutSeconds() * 1000UL;
  bool stayAwake = webRestartPending() || actBusy() || (powerAlwaysOn() && !rt.setupMode);
  if (batteryEmpty() && idle > 5000) stayAwake = false, limit = 5000;
  if (!stayAwake && idle >= limit) goToSleep();

  delay(5);
}
