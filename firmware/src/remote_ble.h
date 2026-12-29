#pragma once
// Shelly's (Plus, Pro, Gen3, Gen4) bedienen via Bluetooth, zonder wifi.
//
// De afstandsbediening zendt een kort bericht uit; op de Shelly luistert een klein script
// (remote_ble_script.h). Elk bericht heeft een volgnummer en een handtekening met een geheime
// sleutel: anderen kunnen dus niets schakelen, en een opgenomen bericht werkt geen tweede keer.
// Het is eenrichtingsverkeer: we weten niet of het is aangekomen.
#include <Arduino.h>
#include <string>

enum class BleAct : uint8_t { On = 1, Off, Toggle, Bright, TimerMinutes, TimerStop };

static const uint8_t BLE_FRAME = 20;
void   bleFrame(uint8_t out[BLE_FRAME], const uint32_t key[4], const uint8_t mac[6], bool light, uint8_t ch,
                BleAct act, uint16_t value, uint32_t counter);

bool   bleSend(const char *mac12, bool light, uint8_t ch, BleAct act, uint16_t value);
bool   bleBusy();            // zendt nog
void   bleLoop();
void   bleStop();            // voor het slapen
void   bleClear();           // fabrieksinstellingen: nieuwe sleutel
std::string bleScript();     // script voor op de Shelly, met onze sleutel erin
const char *bleScriptName();
