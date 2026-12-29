#pragma once
// Wifi: verbinden met je eigen netwerk, of een beveiligd instelnetwerk (access point)
// als er nog niets is ingesteld of als je F1+F2 vasthoudt.
#include <Arduino.h>

void wlanBegin(bool fromSleep);   // na slaap eerst snel via het laatst gebruikte access point
void wlanLoop();
void wlanStartSetup();
void wlanStopSetup();

bool wlanConnected();             // thuis of op een netwerk van een Shelly
bool wlanHome();                  // op je thuiswifi
bool wlanHomeMissing();           // je thuiswifi is er nu niet
String wlanNet();                 // naam van het Shelly-netwerk waar we op zitten
bool wlanApActive();
uint8_t wlanApClients();          // telefoons op het instelnetwerk
String wlanApSsid();
String wlanApIp();
String wlanIp();
String wlanSsid();
int wlanRssi();
