#pragma once
// Wifi: verbinden met je eigen netwerk, of een eigen setup-netwerk (access point)
// met captive portal als er nog niets is ingesteld of verbinden niet lukt.
#include <Arduino.h>

void wlanBegin();
void wlanBeginFast();      // snelle herverbinding met cached BSSID/channel (na deep sleep)
void wlanLoop();
void wlanStartSetup();     // setup-netwerk handmatig aanzetten (F1 + F2 vasthouden)

bool wlanConnected();
bool wlanApActive();
String wlanApSsid();
String wlanApIp();
String wlanIp();
String wlanSsid();
int wlanRssi();
