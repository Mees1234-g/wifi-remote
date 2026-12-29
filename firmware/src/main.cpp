// Wifi-afstandsbediening (Seeed XIAO ESP32-S3)
//
//  v0.10.0: tabblad Apparaten, aan/uit onder lang indrukken, terugmelding met de echte stand
//  v0.9.0: kiezen op de webpagina; VEXON, Bluetooth, eigen wifi van de Shelly's en Matter
//  v0.6.0: Shelly's rechtstreeks via je eigen wifi, zonder Home Assistant
//  v0.5.3: laden herkennen (ook in slaap), wifi-sterkte, juiste melding bij F1-F4
//  v0.5.0: nieuw scherm, bevestiging van elke opdracht, sterkste access point,
//          beveiligd instelnetwerk met QR-code, webpagina met code
//  v0.4.x: apparaten, timers, infopagina's, muziek
//  v0.3.0: deep sleep, klok, instelmodus, OTA

#include <Arduino.h>
#include <esp_sleep.h>
#include "remote_actions.h"
#include "remote_ble.h"
#include "remote_charge.h"
#include "remote_clock.h"
#include "remote_devices.h"
#include "remote_ha.h"
#include "remote_hw.h"
#include "remote_matter.h"
#include "remote_options.h"
#include "remote_power.h"
#include "remote_settings.h"
#include "remote_shelly.h"
#include "remote_sleep.h"
#include "remote_state.h"
#include "remote_ui.h"
#include "remote_version.h"
#include "remote_vexon.h"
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

RTC_DATA_ATTR static ChargeState chargeState;
static ChargeDetect charge(chargeState);

static void checkCharger(uint32_t now) {
  static bool sureBefore = false;
  bool sure = hwOnCharger();
  if (sure || sureBefore) charge.certain(sure);
  sureBefore = sure;

  // Schatten op spanning: alleen als de verbinding staat, want zoeken naar wifi
  // kost veel en wisselend stroom.
  static uint32_t tSample = 0, stableAt = 0;
  if (!rt.linked) stableAt = 0;
  else if (!stableAt) stableAt = max<uint32_t>(1, now);
  if (!stableAt || now - stableAt < 3000) charge.restart();
  else if (!sure && now - tSample >= 100) {
    tSample = now;
    charge.awake(hwBatteryVolts(), now);
  }

  if (charge.charging() == rt.charging) return;
  rt.charging = charge.charging();
  rt.vbat = 0;                        // andere belasting: niet middelen met de oude waarde
  if (rt.charging) uiShowCharging();
  else uiToast("Lader eruit");
  sleepResetIdle();
}

static void updateWifiBars() {
  if (!wlanConnected()) {
    rt.wifiBars = 0;
    return;
  }
  // Pas een streepje wisselen als het verschil duidelijk is, anders blijft hij springen.
  int rssi = wlanRssi();
  uint8_t up = rssi >= -57 ? 3 : rssi >= -69 ? 2 : 1, down = rssi >= -63 ? 3 : rssi >= -75 ? 2 : 1;
  if (!rt.wifiBars) rt.wifiBars = rssi >= -60 ? 3 : rssi >= -72 ? 2 : 1;
  else rt.wifiBars = constrain(rt.wifiBars, up, down);
}

static void readBattery() {
  // Middelen: tijdens het zenden zakt de spanning steeds even in.
  float v = hwBatteryVolts();
  rt.vbat = rt.vbat > 0 ? rt.vbat + (v - rt.vbat) * 0.2f : v;
  rt.batPct = hwBatteryPercent(powerCurveVolts(rt.vbat));
}

// Onder 2,5 V is er geen accu aangesloten (alleen USB); dan niet ingrijpen.
static bool batteryEmpty() { return !rt.charging && rt.vbat > 2.5f && rt.vbat < BATTERY_EMPTY_V; }

static void goToSleep() {
  haDisconnect();
  bleStop();
  delay(50);
  devicesSaveRtc();
  rtcCache.sleepCount++;
  charge.beforeSleep();
  sleepEnter();
}

// Elke 6 uur: accu melden en weer slapen. Het scherm blijft uit.
static void handleTimerWake() {
  Serial.println("Timer-wake: accu melden");
  sleepReported();
  if (batteryEmpty() || !settingsHasMqtt()) sleepEnter();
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
    auto fresh = [] {
      for (uint8_t i = 0; i < deviceCount; i++)
        if (!devices[i].fresh && devicesKind(devices[i].entityId) == Kind::Ha) return false;
      return true;
    };
    while (!fresh() && millis() - t0 < 1000) {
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
  if (!byTimer) hwKeysBegin(byKey);   // zo vroeg mogelijk, anders mist hij een korte druk
  // Net op de lader gelegd? In slaap kijkt hij elke 30 s; het scherm gaat dan aan.
  bool wasCharging = charge.charging();
  bool plugged = charge.quiet(hwQuietVolts());
  if (hwVbusPin()) {
    charge.certain(true);
    plugged = !wasCharging;
  }
  // Niets te melden, of een knop bleef ingedrukt bij het inslapen: weer verder slapen.
  if (byTimer && !plugged && (sleepRetryPending() || !sleepReportDue())) sleepEnter();
  if (byTimer && plugged) {
    byTimer = false;
    hwKeysBegin(false);
  }
  Serial.printf("\n=== Wifi-afstandsbediening %s (%s) ===\n", FW_VERSION, deviceId().c_str());

  clockEarly();
  optionsLoad();
  settingsLoad();
  powerLoad();
  shellyLoad();
  vexonLoad();
  devicesLoadNvs();
  devicesLoadRtc();
  rt.charging = charge.charging();
  readBattery();
  if (byTimer) handleTimerWake();     // keert niet terug

  hwDisplayBegin();
  uiBegin();
  if (plugged) uiShowCharging();
  if (batteryEmpty()) {
    uiMessage("Accu is leeg", "Sluit de USB-lader aan");
    delay(3000);
    sleepEnter();
  }
  rt.setupMode = !settingsHasWifi();
  awakeSince = millis();
  uiDraw();                           // meteen de laatst bekende standen

  haBegin();
  wlanBegin(byKey || sleepHasCache());
  shellyBegin();
  vexonBegin();
  webBegin();
  clockBegin();
  sleepResetIdle();
  if (!rt.charging && rt.batPct < 15 && rt.vbat > 2.5f) uiToast("Accu bijna leeg");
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
  shellyLoop();
  vexonLoop();
  matterLoop();
  actLoop();                          // vóór haLoop: dat kan even blokkeren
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
  rt.linked = wlanConnected() && (!wlanHome() || ((online || !settingsHasMqtt()) && (!options.vexon || !vexonPaired() || vexonOnline())));
  rt.connecting = !rt.linked && !wlanHomeMissing() && settingsHasWifi() && now - awakeSince < CONNECT_MS;

  // Verbonden: de processor mag rustig aan doen, dat scheelt stroom.
  static bool slow = false;
  if (rt.linked && !slow) slow = setCpuFrequencyMhz(80);

  checkCharger(now);
  static uint32_t tBat = 0, tPub = 0;
  if (now - tBat >= 2000 || rt.vbat <= 0) {
    tBat = now;
    readBattery();
    updateWifiBars();
  }
  if (online && now - tPub >= 60000) {
    tPub = now;
    haPublishState();
  }

  if (wlanConnected() != (rt.wifiBars > 0)) updateWifiBars();

  static uint32_t tDraw = 0;
  if (devicesDirty) dirty = true;
  devicesDirty = false;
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
