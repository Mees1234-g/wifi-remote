#pragma once
// Koppeling met Home Assistant via MQTT (met MQTT Discovery: het apparaat
// verschijnt vanzelf in Home Assistant).
#include <Arduino.h>
#include "remote_hw.h"

void haBegin();
void haLoop();
bool haConnected();
String haStatusText();
String haBaseTopic();   // bv. "wifiremote/wifiremote_a1b2c3"

void haPublishKey(uint8_t key, Press type);
void haPublishState();  // accu, wifi-sterkte, IP
void haPublishConfig(); // lijst van ingestelde lampen
bool haPublish(const char *sub, const char *payload);   // naar wifiremote/<id><sub>
void haClearNotify();   // melding gelezen: ook bij de broker weghalen
void haDisconnect();    // netjes afmelden voor deep sleep (geen LWT "offline")
