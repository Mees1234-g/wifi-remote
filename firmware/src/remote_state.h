#pragma once
// Actuele toestand die meerdere onderdelen nodig hebben (scherm, webpagina, MQTT).
#include <Arduino.h>

struct RuntimeState {
  float vbat = 0;
  uint8_t batPct = 0;
  const char *lastKey = "-";
  bool setupMode = false;   // koppelscherm actief (F1+F2 of nog geen wifi ingesteld)
  bool connecting = true;   // nog bezig met verbinden na het wakker worden
};

extern RuntimeState rt;
