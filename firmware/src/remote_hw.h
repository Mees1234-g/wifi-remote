#pragma once
// Hardware van de print: display, knoppenmatrix en accumeting.
#include <Arduino.h>
#include <U8g2lib.h>
#include "remote_keylogic.h"

extern U8G2 *oled;   // nullptr als er geen display gevonden is

void hwKeysBegin(bool fromSleep);   // zo vroeg mogelijk: leest de weckknop, start daarna de knoppentaak
void hwKeysStop();                  // voor deep sleep
bool hwPollKeys(KeyEvent &ev);      // true = er is een knopgebeurtenis
uint16_t hwKeysDown();              // knoppen die nu ingedrukt zijn (bitmasker)
uint32_t hwKeyHeldMs(uint8_t key);  // hoe lang een knop al wordt vastgehouden

void hwDisplayBegin();
float hwBatteryVolts();
uint8_t hwBatteryPercent(float volts);
float hwQuietVolts();               // vaste omrekening, om metingen onderling te vergelijken
bool hwVbusPin();                   // 5 V gemeten op D6 (alleen met de weerstanden)
bool hwOnCharger();                 // zeker: USB van een computer of 5 V op D6
const char *keyName(uint8_t key);   // "F1", "OK", "Omhoog", ...
const char *keyId(uint8_t key);     // "f1", "ok", "up", ...
