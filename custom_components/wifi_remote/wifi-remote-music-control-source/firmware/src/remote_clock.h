#pragma once
// NTP-klok: bij elke wake-up de tijd ophalen van het internet.
#include <Arduino.h>

void clockBegin();         // NTP instellen (roep aan na WiFi verbonden)
void clockLoop();          // periodiek de tijd verversen
String clockTime();        // "HH:MM" of "--:--" als nog niet gesynchroniseerd
bool clockValid();         // is de tijd gesynchroniseerd?
