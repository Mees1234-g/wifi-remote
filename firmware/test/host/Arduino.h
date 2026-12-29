#pragma once
// Kleine vervanger van Arduino.h, zodat de schermcode op een pc kan draaien.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unistd.h>
using String = std::string;
using std::max;
using std::min;
using std::isnan;
#define RTC_DATA_ATTR
#define constrain(v, a, b) ((v) < (a) ? (a) : (v) > (b) ? (b) : (v))
extern uint32_t fakeMillis;
inline uint32_t millis() { return fakeMillis; }
inline void delay(int ms) { usleep(ms * 1000); }
inline long random(long a, long) { return a; }
#if !__GLIBC_PREREQ(2, 38)
inline size_t strlcpy(char *d, const char *s, size_t n) {
  size_t l = strlen(s);
  if (n) { size_t c = l < n - 1 ? l : n - 1; memcpy(d, s, c); d[c] = 0; }
  return l;
}
#endif
