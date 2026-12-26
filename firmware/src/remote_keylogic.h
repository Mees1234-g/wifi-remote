#pragma once
// Knoppenlogica zonder hardware: ontdenderen, kort/lang, herhalen en combinaties.
// Staat apart zodat hij op een pc getest kan worden (zie firmware/test).
#include <stdint.h>

// Volgorde = bitnummer in de matrix (rij * 3 + kolom)
enum Key : uint8_t { KEY_F3, KEY_DOWN, KEY_F4, KEY_F1, KEY_OK, KEY_F2, KEY_LEFT, KEY_UP, KEY_RIGHT, KEY_COUNT };

// Short en Long gaan naar Home Assistant. Het scherm gebruikt voor de pijlen
// Down en Repeat (reageert meteen), en voor OK en F1-F4 Short en Long.
enum class Press : uint8_t { Down, Repeat, Short, Long };

struct KeyEvent {
  uint8_t key;
  Press type;
};

class KeyLogic {
public:
  static constexpr uint32_t LONG_MS = 600;
  static constexpr uint32_t REPEAT_START_MS = 450;
  static constexpr uint32_t REPEAT_MS = 130;

  // Elke 10 ms aanroepen met de ruwe matrixstand. emit(KeyEvent) krijgt de gebeurtenissen.
  template <class F> void feed(uint16_t raw, uint32_t now, F emit) {
    ignored &= raw | lastRaw | stable;       // al losgelaten: weer gewoon meedoen
    if (raw == lastRaw && raw != stable) {   // twee keer hetzelfde gelezen = ontdenderd
      uint16_t pressed = raw & ~stable, released = stable & ~raw;
      stable = raw;
      bool combo = __builtin_popcount(stable) >= 2;
      for (uint8_t i = 0; i < KEY_COUNT; i++) {
        uint16_t bit = 1u << i;
        if (pressed & bit) {
          downAt[i] = repeatAt[i] = now;
          longDone &= ~bit;
          if (!combo && !(ignored & bit)) emit(KeyEvent{i, Press::Down});
        }
        if (released & bit) {
          if (!((ignored | longDone) & bit)) emit(KeyEvent{i, Press::Short});
          ignored &= ~bit;
          longDone &= ~bit;
        }
      }
      if (combo) ignored |= stable;          // combinatie: geen losse knoppen
    }
    lastRaw = raw;

    for (uint8_t i = 0; i < KEY_COUNT; i++) {
      uint16_t bit = 1u << i;
      if (!(stable & bit) || (ignored & bit)) continue;
      uint32_t held = now - downAt[i];
      if (!(longDone & bit) && held >= LONG_MS) {
        longDone |= bit;
        emit(KeyEvent{i, Press::Long});
      }
      if (held >= REPEAT_START_MS && now - repeatAt[i] >= REPEAT_MS) {
        repeatAt[i] = now;
        emit(KeyEvent{i, Press::Repeat});
      }
    }
  }

  uint16_t down() const { return stable; }
  // Deze knoppen doen niets tot ze zijn losgelaten (de knop waarmee je hem wekt).
  void ignore(uint16_t mask) { ignored |= mask; }
  uint32_t heldMs(uint8_t key, uint32_t now) const {
    uint16_t bit = 1u << key;
    return (stable & bit) && !((ignored | longDone) & bit) ? now - downAt[key] : 0;
  }

private:
  volatile uint16_t stable = 0;
  uint16_t lastRaw = 0, longDone = 0, ignored = 0;
  uint32_t downAt[KEY_COUNT] = {}, repeatAt[KEY_COUNT] = {};
};
