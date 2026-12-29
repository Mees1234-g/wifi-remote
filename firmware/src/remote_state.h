#pragma once
// Actuele toestand die meerdere onderdelen nodig hebben (scherm, webpagina, MQTT).
#include <Arduino.h>

struct RuntimeState {
  float vbat = 0;
  uint8_t batPct = 0;
  bool charging = false;    // aan de lader
  uint8_t wifiBars = 0;     // 0 = geen wifi, 1 = zwak, 2 = goed, 3 = sterk
  const char *lastKey = "-";
  bool setupMode = false;   // koppelscherm actief (F1+F2 of nog geen wifi ingesteld)
  bool linked = false;      // alles wat is ingesteld heeft verbinding
  bool connecting = true;   // nog bezig met verbinden na het wakker worden
};

extern RuntimeState rt;
