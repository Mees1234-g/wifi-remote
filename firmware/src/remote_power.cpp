#include "remote_power.h"
#include <Preferences.h>

static uint16_t timeoutSeconds = 30;
static bool alwaysOn = false;
static bool bigText = false;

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
