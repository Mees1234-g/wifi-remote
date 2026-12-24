#pragma once
// Hardware van de print: display, knoppenmatrix en accumeting.
#include <Arduino.h>
#include <U8g2lib.h>

// Volgorde = bitnummer in de matrix (rij * 3 + kolom)
enum Key : uint8_t { KEY_F3, KEY_DOWN, KEY_F4, KEY_F1, KEY_OK, KEY_F2, KEY_LEFT, KEY_UP, KEY_RIGHT, KEY_COUNT };
enum class Press : uint8_t { Short, Long };

struct KeyEvent {
  uint8_t key;
  Press type;
};

extern U8G2 *oled;   // nullptr als er geen display gevonden is

void hwBegin();
bool hwPollKeys(KeyEvent &ev);   // true = er is een knopgebeurtenis
uint16_t hwKeysDown();           // knoppen die nu ingedrukt zijn (bitmasker)
float hwBatteryVolts();
uint8_t hwBatteryPercent(float volts);
const char *keyName(uint8_t key);  // "F1", "OK", "Omhoog", ...
const char *keyId(uint8_t key);    // "f1", "ok", "up", ...
const char *hwDisplayType();
