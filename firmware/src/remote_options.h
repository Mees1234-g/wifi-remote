#pragma once
// Keuzes van de webpagina: welke verbindingen en welke onderdelen van het scherm gebruik je?
#include <Arduino.h>

struct Options {
  bool shelly, vexon, ha, ble, shellyNet, matter;           // verbindingen
  bool tabLamps, tabDevices, tabMedia, tabHouse, tabNotify, tabHelp;   // pagina's op het scherm
  bool timers;
};
extern Options options;

void   optionsLoad();
String optionsJson();
bool   optionsApply(const char *json);   // false = combinatie kan niet
void   optionsClear();
