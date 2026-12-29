#pragma once
// Laden herkennen aan de accuspanning, zonder extra onderdelen.
//
// Komt er een lader aan, dan hoeft de accu het apparaat niet meer te voeden en loopt er juist
// stroom naar binnen. Door de inwendige weerstand springt de spanning dan enkele tientallen
// millivolts omhoog; bij loskoppelen zakt hij weer. Dit is een schatting: de drempels zijn
// berekend, niet gemeten. USB van een computer en de 5V-draad op D6 zijn wel zeker.
//
// Zonder hardware, zodat het op een pc getest kan worden.
#include <stdint.h>

struct ChargeState {        // blijft bewaard in het RTC-geheugen
  uint32_t magic;
  float last, low, peak;
  uint8_t settle;           // eerste metingen na gebruik: accu herstelt nog
  bool charging;
};

class ChargeDetect {
public:
  static constexpr uint32_t MAGIC = 0xC4A26E01;
  explicit ChargeDetect(ChargeState &state) : s(state) {}

  // Meting vlak na het ontwaken: altijd dezelfde belasting, dus goed te vergelijken.
  // true = zojuist begonnen met laden.
  bool quiet(float v) {
    if (v < 2.5f) return false;                      // geen accu
    if (s.magic != MAGIC) {
      s = {};
      s.magic = MAGIC;
      s.last = s.low = s.peak = v;
      return false;
    }
    bool before = s.charging;
    float step = v - s.last;
    if (!s.charging) {
      if (v < s.low) s.low = v;
      if (step >= (s.settle ? 0.022f : 0.014f) || v - s.low >= 0.035f) set(true, v);
    } else {
      if (v > s.peak) s.peak = v;
      if (step <= -0.012f || s.peak - v >= 0.030f) set(false, v);
    }
    s.last = v;
    if (s.settle) s.settle--;
    return s.charging && !before;
  }

  // Tijdens gebruik, elke 100 ms. Vergelijkt de hoogste waarde per 2 s, want bij het
  // zenden zakt de spanning steeds even in. true = de toestand is veranderd.
  bool awake(float v, uint32_t now) {
    if (v < 2.5f) return false;
    if (!count) { windowAt = now; top = v; count = 1; }
    if (v > top) top = v;
    if (now - windowAt < 2000) return false;
    for (int i = 4; i > 0; i--) w[i] = w[i - 1];
    w[0] = top;
    top = v;
    windowAt = now;
    if (count < 6) count++;
    if (count < 6) return false;                     // eerst vijf vensters vullen
    float newLow = w[0] < w[1] ? w[0] : w[1], newHigh = w[0] > w[1] ? w[0] : w[1];
    float oldLow = w[2], oldHigh = w[2];
    for (int i = 3; i < 5; i++) {
      if (w[i] < oldLow) oldLow = w[i];
      if (w[i] > oldHigh) oldHigh = w[i];
    }
    bool before = s.charging;
    if (!s.charging && newLow - oldHigh >= 0.015f) s.charging = true;
    else if (s.charging && oldLow - newHigh >= 0.015f) s.charging = false;
    if (s.charging == before) return false;
    s.low = 9;                                       // opnieuw beginnen met vergelijken
    s.peak = 0;
    count = 0;
    return true;
  }
  void restart() { count = 0; }                      // belasting veranderd (bv. net verbonden)

  // Zeker weten: USB-dataverkeer of 5 V gemeten.
  void certain(bool on) { s.charging = on; s.low = 9; s.peak = 0; }
  void beforeSleep() { s.settle = 2; }
  bool charging() const { return s.magic == MAGIC && s.charging; }

private:
  void set(bool on, float v) { s.charging = on; s.low = s.peak = v; }
  ChargeState &s;
  float w[5] = {}, top = 0;
  uint32_t windowAt = 0;
  uint8_t count = 0;
};
