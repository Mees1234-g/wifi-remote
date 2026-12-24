#include "remote_devices.h"
#include <Preferences.h>
#include <ArduinoJson.h>

DeviceInfo devices[MAX_DEVICES];
uint8_t    deviceCount = 0;
int8_t     favorites[MAX_FAVORITES] = {-1, -1, -1, -1};
InfoEnergy  infoEnergy;
InfoClimate infoClimate;
InfoMedia   infoMedia;
InfoNotify  infoNotify;

// NVS-namespace apart van de wifi/mqtt-instellingen
static Preferences dp;

void devicesClearNvs() {
  if (dp.begin("devs", false)) {
    dp.clear();
    dp.end();
  }
  deviceCount = 0;
  for (uint8_t i = 0; i < MAX_FAVORITES; i++) favorites[i] = -1;
}

void devicesLoadNvs() {
  dp.begin("devs", true);
  deviceCount = dp.getUChar("cnt", 0);
  if (deviceCount > MAX_DEVICES) deviceCount = MAX_DEVICES;

  for (uint8_t i = 0; i < deviceCount; i++) {
    char k[8];
    snprintf(k, sizeof(k), "e%u", i);
    String eid = dp.getString(k, "");
    strlcpy(devices[i].entityId, eid.c_str(), sizeof(devices[i].entityId));

    snprintf(k, sizeof(k), "n%u", i);
    String nm = dp.getString(k, "");
    strlcpy(devices[i].name, nm.c_str(), sizeof(devices[i].name));

    devices[i].stateOn    = false;
    devices[i].stateKnown = false;
  }

  for (uint8_t i = 0; i < MAX_FAVORITES; i++) {
    char k[8];
    snprintf(k, sizeof(k), "f%u", i);
    favorites[i] = dp.getChar(k, -1);
    if (favorites[i] >= (int8_t)deviceCount) favorites[i] = -1;
  }
  dp.end();
}

void devicesSaveNvs() {
  dp.begin("devs", false);
  dp.putUChar("cnt", deviceCount);
  for (uint8_t i = 0; i < MAX_DEVICES; i++) {
    char k[8];
    snprintf(k, sizeof(k), "e%u", i);
    if (i < deviceCount) dp.putString(k, devices[i].entityId);
    else                 dp.remove(k);
    snprintf(k, sizeof(k), "n%u", i);
    if (i < deviceCount) dp.putString(k, devices[i].name);
    else                 dp.remove(k);
  }
  for (uint8_t i = 0; i < MAX_FAVORITES; i++) {
    char k[8];
    snprintf(k, sizeof(k), "f%u", i);
    dp.putChar(k, favorites[i]);
  }
  dp.end();
}

void devicesParseStates(const char *json) {
  JsonDocument doc;
  if (deserializeJson(doc, json)) return;
  JsonArray arr = doc.as<JsonArray>();
  for (JsonObject o : arr) {
    const char *eid = o["entity_id"];
    if (!eid) continue;
    for (uint8_t i = 0; i < deviceCount; i++) {
      if (strcmp(devices[i].entityId, eid) == 0) {
        const char *st = o["state"];
        devices[i].stateOn    = st && strcmp(st, "on") == 0;
        devices[i].stateKnown = true;
        const char *nm = o["name"];
        if (nm && devices[i].name[0] == '\0')
          strlcpy(devices[i].name, nm, sizeof(devices[i].name));
        break;
      }
    }
  }
}

void energyParse(const char *json) {
  JsonDocument doc;
  if (deserializeJson(doc, json)) return;
  infoEnergy.powerW   = doc["power"]   | 0.0f;
  infoEnergy.todayKwh = doc["today"]   | 0.0f;
  infoEnergy.valid    = true;
}

void climateParse(const char *json) {
  JsonDocument doc;
  if (deserializeJson(doc, json)) return;
  infoClimate.tempIn  = doc["temp"]    | 0.0f;
  infoClimate.humidity= doc["humidity"]| 0.0f;
  infoClimate.tempOut = doc["outside"] | 0.0f;
  infoClimate.valid   = true;
}

void mediaParse(const char *json) {
  JsonDocument doc;
  if (deserializeJson(doc, json)) return;
  strlcpy(infoMedia.state,  doc["state"]  | "idle", sizeof(infoMedia.state));
  strlcpy(infoMedia.title,  doc["title"]  | "",     sizeof(infoMedia.title));
  strlcpy(infoMedia.artist, doc["artist"] | "",     sizeof(infoMedia.artist));
  infoMedia.valid = true;
}

void notifyParse(const char *json) {
  JsonDocument doc;
  if (deserializeJson(doc, json)) return;
  strlcpy(infoNotify.title, doc["title"]   | "", sizeof(infoNotify.title));
  strlcpy(infoNotify.msg,   doc["message"] | "", sizeof(infoNotify.msg));
  infoNotify.at    = millis();
  infoNotify.valid = true;
}

String devicesConfigJson() {
  JsonDocument doc;
  JsonArray arr = doc["entities"].to<JsonArray>();
  for (uint8_t i = 0; i < deviceCount; i++)
    arr.add(devices[i].entityId);
  JsonArray names = doc["names"].to<JsonArray>();
  for (uint8_t i = 0; i < deviceCount; i++) names.add(devices[i].name);
  JsonArray fav = doc["favorites"].to<JsonArray>();
  for (uint8_t i = 0; i < MAX_FAVORITES; i++) fav.add(favorites[i]);
  String out;
  serializeJson(doc, out);
  return out;
}

bool devicesApplyConfig(const char *json) {
  JsonDocument doc;
  if (deserializeJson(doc, json)) return false;
  JsonArray entities = doc["entities"].as<JsonArray>();
  JsonArray names = doc["names"].as<JsonArray>();
  JsonArray fav = doc["favorites"].as<JsonArray>();
  if (entities.isNull() || names.isNull() || fav.isNull() ||
      entities.size() > MAX_DEVICES || names.size() != entities.size() ||
      fav.size() != MAX_FAVORITES) return false;
  DeviceInfo next[MAX_DEVICES] = {};
  int8_t nextFav[MAX_FAVORITES];
  uint8_t count = 0;
  for (JsonVariant value : entities) {
    const char *id = value.as<const char *>();
    const char *name = names[count].as<const char *>();
    if (!id || !*id || strlen(id) >= sizeof(next[0].entityId) || !name) return false;
    for (uint8_t i = 0; i < count; i++) if (!strcmp(next[i].entityId, id)) return false;
    strlcpy(next[count].entityId, id, sizeof(next[count].entityId));
    strlcpy(next[count].name, name, sizeof(next[count].name));
    count++;
  }
  for (uint8_t i = 0; i < MAX_FAVORITES; i++) {
    int v = fav[i] | -2;
    if (v < -1 || v >= count) return false;
    nextFav[i] = v;
  }
  memcpy(devices, next, sizeof(devices));
  memcpy(favorites, nextFav, sizeof(favorites));
  deviceCount = count;
  devicesSaveNvs();
  return true;
}
