#pragma once
// Shelly's rechtstreeks bedienen over je eigen wifi, zonder Home Assistant.
//
// Gen1 (o.a. Dimmer 2) via /light/0 en /relay/0, Gen2 en nieuwer via /rpc.
// Het netwerkverkeer loopt in twee eigen taken (opdrachten en standen), zodat een Shelly
// die niet antwoordt het scherm en de knoppen niet ophoudt.
//
// Zonder thuiswifi zijn er twee wegen:
//  - Bluetooth (zie remote_ble.h), voor alles behalve Gen1;
//  - het eigen wifi van de Shelly's: één hoofd-Shelly zendt een netwerk uit waar de Gen1-dimmers
//    op inloggen (hun reservewifi); andere Shelly's bereiken we op hun eigen netwerk.
//
// Een lamp heet hier "shelly/<mac>/light0" of "shelly/<mac>/relay0".
#include <Arduino.h>

void shellyLoad();                       // bekende Shelly's uit het flashgeheugen
void shellyBegin();                      // taken starten
void shellyLoop();                       // antwoorden verwerken en standen ophalen
void shellyClear();                      // fabrieksinstellingen
bool shellyKnown(const char *id);        // hoort deze lamp bij een bekende Shelly?
void shellyPrune();                      // Shelly's zonder lamp vergeten

enum class Path : uint8_t { None, Wifi, Ble };
Path shellyPath(const char *id, uint8_t route);        // None = (nog) geen weg naar deze lamp

// action: turn_on, turn_off, toggle, brightness (%), timer_off_in (seconden), timer_cancel
bool shellySend(uint16_t cmdId, const char *id, Path path, const char *action, int32_t value, uint32_t timerAt);
bool shellyNeedsNet(const char *id, uint8_t route, char *ssid, char *pass);   // welk Shelly-netwerk hoort bij deze lamp?
bool shellyMainNet(char *ssid, char *pass);            // netwerk van de hoofd-Shelly

// Voor de webpagina
void shellyFind();                                     // zoeken op het netwerk
bool shellyProbe(const char *ip, const char *pass);    // één Shelly uitlezen
bool shellySetBle(const char *mac, bool on);            // script op de Shelly zetten of weghalen
bool shellyPrepareNet(const char *mainMac);            // alle Shelly's klaarzetten voor gebruik zonder thuiswifi
String shellyJson();
