#include "remote_clock.h"
#include "remote_sleep.h"
#include <time.h>
#include <esp_sntp.h>

static bool synced = false;
static uint32_t lastCheck = 0;

void clockBegin() {
  // Nederlandse tijdzone: CET-1CEST,M3.5.0/2,M10.5.0/3
  configTzTime("CET-1CEST,M3.5.0/2,M10.5.0/3", "pool.ntp.org", "time.google.com");
}

void clockLoop() {
  uint32_t now = millis();
  if (now - lastCheck < 1000) return;
  lastCheck = now;

  struct tm t;
  if (getLocalTime(&t, 0)) {
    synced = true;
    char buf[6];
    snprintf(buf, sizeof(buf), "%02d:%02d", t.tm_hour, t.tm_min);
    sleepSaveClock(buf);
  }
}

String clockTime() {
  if (!synced) {
    // Als we uit deep sleep komen, staat de laatst bekende tijd in de cache
    if (sleepHasCache() && rtcCache.clockStr[0]) {
      return String(rtcCache.clockStr);
    }
    return "--:--";
  }
  struct tm t;
  if (!getLocalTime(&t, 0)) return "--:--";
  char buf[6];
  snprintf(buf, sizeof(buf), "%02d:%02d", t.tm_hour, t.tm_min);
  return String(buf);
}

bool clockValid() { return synced; }
