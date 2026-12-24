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
void haDisconnect();    // netjes afmelden voor deep sleep (geen LWT "offline")

// Fase 2/3: commando's naar HA
void haPublishCmd(const char *action, const char *entityId);
void haPublishBrightness(const char *entityId, uint8_t percent);
void haPublishTimerIn(const char *entityId, uint16_t minutes);
void haPublishTimerAt(const char *entityId, const char *time);  // "HH:MM"
void haPublishConfig();  // stuur lijst van geconfigureerde entiteiten
