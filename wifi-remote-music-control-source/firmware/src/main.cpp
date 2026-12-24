// Wifi-afstandsbediening v0.4.0 (Seeed XIAO ESP32-S3)
//
//  Nieuw in v0.4.0:
//  - Apparaten bedienen vanuit Home Assistant (max 8 devices)
//  - Timer-functies: "uit over" en "uit om"
//  - Info-pagina's: energie, klimaat, muziek, meldingen
//  - F1–F4 als favoriet-sneltoetsen
//  - Navigatie met LEFT/RIGHT door pagina's
//  - Apparaten instellen via de webinterface
//  - HA automation package (YAML) voor bidirectionele controle
//
//  v0.3.0: Deep sleep, NTP klok, home screen, setup mode, OTA
//  v0.2.0: Webinterface, MQTT discovery, knoppen en accu
//  v0.1.0: Hardware test

#include <Arduino.h>
#include "remote_hw.h"
#include "remote_settings.h"
#include "remote_state.h"
#include "remote_version.h"
#include "remote_wlan.h"
#include "remote_web.h"
#include "remote_ha.h"
#include "remote_sleep.h"
#include "remote_power.h"
#include "remote_clock.h"
#include "remote_devices.h"
#include "remote_ui.h"
#include <esp_sleep.h>

RuntimeState rt;

static const uint16_t SETUP_COMBO = (1u << KEY_F1) | (1u << KEY_F2);
static const uint16_t IP_COMBO = (1u << KEY_F3) | (1u << KEY_F4);
static const uint32_t SETUP_HOLD_MS = 3000;
static const uint32_t FORCED_AP_MS = 600000;        // instelmodus: 10 min

static bool lastKeyLong = false;
static bool manualSetup = false;
static uint32_t setupStartedAt = 0;

static void readBattery() {
  rt.vbat = hwBatteryVolts();
  rt.batPct = hwBatteryPercent(rt.vbat);
  sleepSaveBattery(rt.batPct, rt.vbat);
}

// 6-uurlijkse timer-wake: accu melden en weer slapen
static void handleTimerWake() {
  Serial.println("Timer-wake: accu melden");
  rt.timerWake = true;
  readBattery();

  // Accu te laag? Geen wifi proberen, direct weer slapen
  if (rt.vbat < 3.30f) {
    Serial.printf("Accu te laag (%.2f V), geen wifi\n", rt.vbat);
    sleepEnter();
    return;  // keert niet terug
  }

  // Wifi verbinden om accu te melden
  wlanBeginFast();
  uint32_t t0 = millis();
  while (!wlanConnected() && millis() - t0 < 8000) {
    delay(10);
    wlanLoop();
  }

  if (wlanConnected()) {
    haBegin();
    // Probeer MQTT te verbinden (max 5 s)
    t0 = millis();
    while (!haConnected() && millis() - t0 < 5000) {
      haLoop();
      delay(10);
    }
    if (haConnected()) {
      haPublishState();
      delay(100);
      haDisconnect();
    }
  }

  sleepEnter();
  // keert niet terug
}

void setup() {
  Serial.begin(115200);
  // Een korte timer-wake probeert een nog ingedrukte weckknop opnieuw.
  uint32_t wakeCauses = esp_sleep_get_wakeup_causes();
  if ((wakeCauses & (1u << ESP_SLEEP_WAKEUP_TIMER)) &&
      !(wakeCauses & (1u << ESP_SLEEP_WAKEUP_EXT1)) && sleepRetryPending()) {
    sleepBegin();
    sleepEnter();
  }
  uint32_t t0 = millis();
  // Wacht niet op de seriële monitor bij het wakker worden.
  Serial.printf("\n=== Wifi-afstandsbediening %s (%s) ===\n", FW_VERSION, deviceId().c_str());

  settingsLoad();
  powerLoad();
  devicesLoadNvs();
  sleepBegin();
  hwBegin();
  uiBegin();
  readBattery();

  // Check of dit een timer-wake is (niet door een knop)
  esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
  if (cause == ESP_SLEEP_WAKEUP_TIMER) {
    handleTimerWake();
    // keert niet terug
  }

  bool fromSleep = sleepIsWakeFromSleep();
  if (fromSleep) {
    // Leg een nog ingedrukte weckknop vast voordat wifi wordt gestart.
    hwKeysDown();
    delay(12);
    hwKeysDown();
    Serial.printf("Wakker uit deep sleep (#%lu)\n", rtcCache.sleepCount);
    // Direct gecacht scherm tonen, dan wifi op de achtergrond
    uiDrawCached();
    wlanBeginFast();
  } else {
    Serial.println("Eerste opstart (of reset)");
    uiDraw();
    wlanBegin();
  }

  webBegin();
  haBegin();
  clockBegin();
  if (!settingsHasWifi()) rt.setupMode = true;
  sleepResetIdle();
}

void loop() {
  uint32_t now = millis();

  wlanLoop();
  webLoop();
  haLoop();
  clockLoop();
  uiLoop();

  // Knoppen
  KeyEvent ev;
  bool dirty = false;
  while (hwPollKeys(ev)) {
    bool lng = ev.type == Press::Long;
    Serial.printf("Knop: %s%s\n", keyName(ev.key), lng ? " (lang)" : "");
    rt.lastKey = keyName(ev.key);
    rt.lastKeyAt = now;
    lastKeyLong = lng;
    haPublishKey(ev.key, ev.type);
    // Navigatie en acties via het UI-systeem
    uiHandleKey(ev.key, ev.type);
    dirty = true;
    sleepResetIdle();
  }

  static bool ipComboDone = false;
  uint16_t down = hwKeysDown();
  if (down) sleepResetIdle();
  if ((down & IP_COMBO) == IP_COMBO && !ipComboDone) {
    ipComboDone = true;
    uiToggleIp();
    sleepResetIdle();
    dirty = true;
  }
  if (!(down & IP_COMBO)) ipComboDone = false;

  // F1 + F2 vasthouden -> instelmodus
  static uint32_t comboSince = 0;
  static bool comboDone = false;
  if (hwKeysDown() == SETUP_COMBO) {
    if (!comboSince) comboSince = now;
    if (!comboDone && now - comboSince >= SETUP_HOLD_MS) {
      comboDone = true;
      rt.setupMode = true;
      manualSetup = true;
      setupStartedAt = now;
      wlanStartSetup();
      sleepResetIdle();
      dirty = true;
    }
  } else {
    comboSince = 0;
    comboDone = false;
  }

  // Accu elke 2 s meten, elke minuut naar Home Assistant
  static uint32_t tBat = 0, tPub = 0;
  if (now - tBat >= 2000) {
    tBat = now;
    readBattery();
  }
  if (haConnected() && now - tPub >= 60000) {
    tPub = now;
    haPublishState();
  }

  // Track wifi/mqtt status
  rt.wifiReady = wlanConnected();
  rt.mqttReady = haConnected();

  // Scherm: direct bij een knop, verder twee keer per seconde
  static uint32_t tDraw = 0;
  if (dirty || now - tDraw >= 500) {
    tDraw = now;
    uiDraw();
  }

  // ---- Deep sleep logica ----
  bool stayAwake = webRestartPending() || powerAlwaysOn();

  if (!stayAwake && sleepIdleMs() >= (uint32_t)powerTimeoutSeconds() * 1000UL) {
    Serial.printf("Geen activiteit voor %lu ms, ga slapen\n", sleepIdleMs());
    haDisconnect();
    delay(50);
    rtcCache.sleepCount++;
    sleepEnter();
    // keert niet terug
  }

  // Instelmodus: na 10 minuten automatisch uitschakelen
  if (manualSetup && now - setupStartedAt >= FORCED_AP_MS) {
    Serial.println("Instelmodus verlopen");
    manualSetup = false;
    rt.setupMode = false;
  }
}
