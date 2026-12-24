#pragma once
// Instellingen die in het flashgeheugen (NVS) bewaard blijven.
#include <Arduino.h>

struct Settings {
  String wifiSsid;
  String wifiPass;
  String mqttHost;
  uint16_t mqttPort = 1883;
  String mqttUser;
  String mqttPass;
  String name = "Wifi-afstandsbediening";
};

extern Settings settings;

void settingsLoad();
void settingsSave();
void settingsClear();
bool settingsHasWifi();
bool settingsHasMqtt();

String deviceId();   // bv. "wifiremote_a1b2c3" (uit het MAC-adres)
String hostName();   // bv. "wifi-afstandsbediening" (voor mDNS/DHCP)
