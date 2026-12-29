#include "remote_settings.h"
#include "remote_options.h"
#include <Preferences.h>
#include <esp_random.h>

Settings settings;
static Preferences prefs;
static const char *NS = "remote";

void settingsLoad() {
  prefs.begin(NS, true);
  settings.wifiSsid = prefs.getString("ssid", "");
  settings.wifiPass = prefs.getString("pass", "");
  settings.mqttHost = prefs.getString("mhost", "");
  settings.mqttPort = prefs.getUShort("mport", 1883);
  settings.mqttUser = prefs.getString("muser", "");
  settings.mqttPass = prefs.getString("mpass", "");
  settings.name     = prefs.getString("name", "Wifi-afstandsbediening");
  settings.code     = prefs.getString("code", "");
  prefs.end();
  if (settings.name.isEmpty()) settings.name = "Wifi-afstandsbediening";
}

void settingsSave() {
  prefs.begin(NS, false);
  prefs.putString("ssid", settings.wifiSsid);
  prefs.putString("pass", settings.wifiPass);
  prefs.putString("mhost", settings.mqttHost);
  prefs.putUShort("mport", settings.mqttPort);
  prefs.putString("muser", settings.mqttUser);
  prefs.putString("mpass", settings.mqttPass);
  prefs.putString("name", settings.name);
  prefs.end();
}

void settingsClear() {
  prefs.begin(NS, false);
  prefs.clear();
  prefs.end();
  settings = Settings();
}

void settingsEnsureCode() {
  if (settings.code.length() == 8) return;
  // Zonder tekens die op elkaar lijken (0/o, 1/l/i).
  static const char ABC[] = "abcdefghjkmnpqrstuvwxyz23456789";
  settings.code = "";
  for (int i = 0; i < 8; i++) settings.code += ABC[esp_random() % (sizeof(ABC) - 1)];
  prefs.begin(NS, false);
  prefs.putString("code", settings.code);
  prefs.end();
}

bool settingsHasWifi() { return settings.wifiSsid.length() > 0; }
bool settingsHasMqtt() { return options.ha && settings.mqttHost.length() > 0; }

String deviceId() {
  uint64_t mac = ESP.getEfuseMac();   // byte 0 = eerste byte van het MAC-adres
  char buf[24];
  snprintf(buf, sizeof(buf), "wifiremote_%02x%02x%02x",
           (uint8_t)(mac >> 24), (uint8_t)(mac >> 32), (uint8_t)(mac >> 40));
  return String(buf);
}

String hostName() {
  String h;
  bool dash = false;
  for (size_t i = 0; i < settings.name.length() && h.length() < 30; i++) {
    char c = tolower((unsigned char)settings.name[i]);
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
      h += c;
      dash = false;
    } else if (!dash && h.length()) {
      h += '-';
      dash = true;
    }
  }
  while (h.endsWith("-")) h.remove(h.length() - 1);
  if (h.isEmpty()) h = "wifi-afstandsbediening";
  return h;
}
