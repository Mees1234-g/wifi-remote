#pragma once
// VEXON: de eigen miniserver, via https met het certificaat dat bij het koppelen is vastgelegd.
//
// Een lamp heet hier "vexon/<apparaat-id>/<uitgang>". Is VEXON niet bereikbaar en is dezelfde
// Shelly ook rechtstreeks bekend, dan gaat de opdracht vanzelf rechtstreeks (zie remote_actions).
#include <Arduino.h>

void vexonLoad();
void vexonBegin();
void vexonLoop();
void vexonClear();
bool vexonPaired();
bool vexonOnline();              // laatste antwoord was goed
bool vexonDown();                // zeker niet bereikbaar

// action: turn_on, turn_off, toggle, brightness (%)
bool vexonSend(uint16_t cmdId, uint8_t dev, const char *action, int32_t value);

// Voor de webpagina
bool vexonFind(const char *host);       // certificaat ophalen, daarna vingerafdruk tonen
bool vexonPair(const char *code);
void vexonList();                       // alle uitgangen ophalen
String vexonJson();
