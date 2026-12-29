#pragma once
// Klok. De ESP32 telt tijdens deep sleep door; na het verbinden wordt hij via NTP bijgesteld.
#include <Arduino.h>

void clockEarly();     // tijdzone zetten, zodat de klok meteen na het wakker worden klopt
void clockBegin();     // NTP starten (na het starten van wifi)
bool clockValid();     // is de tijd bekend?
uint32_t clockEpoch(); // seconden sinds 1970, 0 = onbekend
uint32_t clockNext(uint16_t minuteOfDay);   // eerstvolgende keer dat het zo laat is, 0 = klok onbekend
int clockMinutes();    // minuten sinds middernacht, -1 = onbekend
