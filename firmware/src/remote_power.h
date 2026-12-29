#pragma once
#include <Arduino.h>

void powerLoad();
uint16_t powerTimeoutSeconds();
void powerSetTimeoutSeconds(uint16_t seconds);
bool powerAlwaysOn();
void powerSetAlwaysOn(bool enabled);
// Accu ijken.
//  - factor: verhouding van de spanningsdeler, in te stellen met een multimeter (webpagina)
//  - vol:    de spanning die bij jouw accu als 100 % telt (Instellingen > Accu vol)
float powerBatteryFactor();
bool powerSetMeasuredVolts(float shown, float measured);   // false = onwaarschijnlijke waarde
float powerBatteryFull();
bool powerSetBatteryFull(float volts);                     // false = accu is niet vol
float powerCurveVolts(float volts);                        // omgerekend naar een accu van 3,30-4,20 V
bool powerBigText();
void powerSetBigText(bool enabled);
