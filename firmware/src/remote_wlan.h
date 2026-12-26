#pragma once
// Wifi: verbinden met je eigen netwerk, of een beveiligd instelnetwerk (access point)
// als er nog niets is ingesteld of als je F1+F2 vasthoudt.
#include <Arduino.h>

void wlanBegin(bool fromSleep);   // na slaap eerst snel via het laatst gebruikte access point
void wlanLoop();
void wlanStartSetup();
void wlanStopSetup();

bool wlanConnected();
bool wlanApActive();
uint8_t wlanApClients();          // telefoons op het instelnetwerk
String wlanApSsid();
String wlanApIp();
String wlanIp();
String wlanSsid();
int wlanRssi();
