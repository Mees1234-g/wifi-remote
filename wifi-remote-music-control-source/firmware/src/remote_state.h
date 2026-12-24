#pragma once
// Actuele toestand die meerdere onderdelen nodig hebben (scherm, webpagina, MQTT).
#include <Arduino.h>

struct RuntimeState {
  float vbat = 0;
  uint8_t batPct = 0;
  String lastKey = "-";
  uint32_t lastKeyAt = 0;
  bool setupMode = false;      // instelmodus actief (F1+F2 of geen wifi)
  bool wifiReady = false;      // wifi verbonden in deze wake-cyclus
  bool mqttReady = false;      // MQTT verbonden in deze wake-cyclus
  bool timerWake = false;      // gewekt door timer (niet door knop)
};

extern RuntimeState rt;
