#include "remote_power.h"
#include <Preferences.h>

static uint16_t timeoutSeconds = 30;
static bool alwaysOn = false;
static bool bigText = false;
static float batFactor = 2.0f;   // twee gelijke weerstanden
static float batFull = 4.20f;
static const float BAT_EMPTY = 3.30f;

static bool validFactor(float f) { return f > 1.8f && f < 2.2f; }
static bool validFull(float v) { return v >= 3.90f && v <= 4.35f; }

static bool validTimeout(uint16_t value) {
  return value == 15 || value == 30 || value == 60 || value == 120 ||
         value == 300 || value == 600;
}

void powerLoad() {
  Preferences p;
  if (!p.begin("power", true)) return;
  uint16_t value = p.getUShort("seconds", 30);
  timeoutSeconds = validTimeout(value) ? value : 30;
  alwaysOn = p.getBool("awake", false);
  bigText = p.getBool("big", false);
  float f = p.getFloat("batf", 2.0f), v = p.getFloat("batv", 4.20f);
  batFactor = validFactor(f) ? f : 2.0f;
  batFull = validFull(v) ? v : 4.20f;
  p.end();
}

uint16_t powerTimeoutSeconds() { return timeoutSeconds; }
bool powerAlwaysOn() { return alwaysOn; }

void powerSetTimeoutSeconds(uint16_t seconds) {
  if (!validTimeout(seconds) || seconds == timeoutSeconds) return;
  Preferences p;
  if (p.begin("power", false)) {
    p.putUShort("seconds", seconds);
    p.end();
  }
  timeoutSeconds = seconds;
}

void powerSetAlwaysOn(bool enabled) {
  if (enabled == alwaysOn) return;
  Preferences p;
  if (p.begin("power", false)) {
    p.putBool("awake", enabled);
    p.end();
  }
  alwaysOn = enabled;
}

static void saveFloat(const char *key, float value) {
  Preferences p;
  if (p.begin("power", false)) {
    p.putFloat(key, value);
    p.end();
  }
}

float powerBatteryFactor() { return batFactor; }

bool powerSetMeasuredVolts(float shown, float measured) {
  if (!(shown > 2.5f) || !(measured > 2.5f) || !validFactor(batFactor * measured / shown)) return false;
  // Het 100 %-punt schuift mee, want dat is met de oude verhouding gemeten.
  float ratio = measured / shown;
  batFactor *= ratio;
  if (batFull != 4.20f) {
    batFull = validFull(batFull * ratio) ? batFull * ratio : 4.20f;
    saveFloat("batv", batFull);
  }
  saveFloat("batf", batFactor);
  return true;
}

float powerBatteryFull() { return batFull; }

bool powerSetBatteryFull(float volts) {
  if (!validFull(volts)) return false;
  batFull = volts;
  saveFloat("batv", volts);
  return true;
}

// Alleen de bovenkant schuift op; "leeg" blijft op dezelfde spanning staan.
float powerCurveVolts(float v) {
  return BAT_EMPTY + (v - BAT_EMPTY) * (4.20f - BAT_EMPTY) / (batFull - BAT_EMPTY);
}

bool powerBigText() { return bigText; }

void powerSetBigText(bool enabled) {
  if (enabled == bigText) return;
  Preferences p;
  if (p.begin("power", false)) {
    p.putBool("big", enabled);
    p.end();
  }
  bigText = enabled;
}
