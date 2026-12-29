#pragma once
// Keuzes van de webpagina: welke verbindingen en welke onderdelen van het scherm gebruik je?
#include <Arduino.h>

struct Options {
  bool shelly, vexon, ha, ble, shellyNet, matter;           // verbindingen
  bool tabMedia, tabHouse, tabNotify, tabHelp, timers;      // scherm
};
extern Options options;

void   optionsLoad();
String optionsJson();
bool   optionsApply(const char *json);   // false = combinatie kan niet
void   optionsClear();
