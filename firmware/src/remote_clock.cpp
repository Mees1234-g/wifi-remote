#include "remote_clock.h"
#include <time.h>

static const char *TZ_NL = "CET-1CEST,M3.5.0/2,M10.5.0/3";

void clockEarly() {
  setenv("TZ", TZ_NL, 1);
  tzset();
}

void clockBegin() { configTzTime(TZ_NL, "pool.ntp.org", "time.google.com"); }

uint32_t clockEpoch() {
  time_t t = time(nullptr);
  return t > 1700000000 ? (uint32_t)t : 0;
}

bool clockValid() { return clockEpoch() != 0; }

int clockMinutes() {
  time_t t = clockEpoch();
  if (!t) return -1;
  struct tm tm;
  localtime_r(&t, &tm);
  return tm.tm_hour * 60 + tm.tm_min;
}

uint32_t clockNext(uint16_t minuteOfDay) {
  time_t now = clockEpoch();
  if (!now) return 0;
  struct tm tm;
  localtime_r(&now, &tm);
  tm.tm_hour = minuteOfDay / 60;
  tm.tm_min = minuteOfDay % 60;
  tm.tm_sec = 0;
  tm.tm_isdst = -1;                 // klopt dan ook in de nacht dat de klok verzet wordt
  struct tm tomorrow = tm;
  time_t at = mktime(&tm);
  if (at <= now) {
    tomorrow.tm_mday++;
    at = mktime(&tomorrow);
  }
  return at;
}
