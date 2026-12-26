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
bool        statesFresh = false;

// Laatst bekende standen, zodat het scherm na het wakker worden meteen klopt.
struct RtcStates {
  uint32_t magic;
  uint8_t count, on, known, dimmable, features;
  uint8_t bright[MAX_DEVICES];
  uint32_t timerAt[MAX_DEVICES];
};
RTC_DATA_ATTR static RtcStates rtcStates;
static const uint32_t STATES_MAGIC = 0x57A7E501;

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

void devicesSaveRtc() {
  rtcStates = {};
  rtcStates.magic = STATES_MAGIC;
  rtcStates.count = deviceCount;
  for (uint8_t i = 0; i < deviceCount; i++) {
    rtcStates.on |= devices[i].on << i;
    rtcStates.known |= devices[i].known << i;
    rtcStates.dimmable |= devices[i].dimmable << i;
    rtcStates.bright[i] = devices[i].bright;
    rtcStates.timerAt[i] = devices[i].timerAt;
  }
  rtcStates.features = infoMedia.valid | infoEnergy.valid << 1 | infoClimate.valid << 2;
}

void devicesLoadRtc() {
  if (rtcStates.magic != STATES_MAGIC || rtcStates.count != deviceCount) return;
  for (uint8_t i = 0; i < deviceCount; i++) {
    devices[i].on = rtcStates.on >> i & 1;
    devices[i].known = rtcStates.known >> i & 1;
    devices[i].dimmable = rtcStates.dimmable >> i & 1;
    devices[i].bright = rtcStates.bright[i];
    devices[i].timerAt = rtcStates.timerAt[i];
  }
  // De tabbladen blijven staan; de waarden volgen zodra er verbinding is.
  infoMedia.valid = rtcStates.features & 1;
  infoMedia.volume = -1;
  infoEnergy = {NAN, NAN, (rtcStates.features & 2) != 0};
  infoClimate = {NAN, NAN, NAN, (rtcStates.features & 4) != 0};
}

// Kopieert tekst en knipt nooit midden in een teken met een accent.
static void copyText(char *dst, const char *src, size_t size) {
  size_t n = strlen(src);
  if (n >= size) {
    n = size - 1;
    while (n && ((uint8_t)src[n] & 0xC0) == 0x80) n--;
  }
  memcpy(dst, src, n);
  dst[n] = '\0';
}

bool devicesParseStates(const char *json) {
  JsonDocument doc;
  if (deserializeJson(doc, json) || !doc.is<JsonArray>()) return false;
  uint32_t now = millis();
  for (JsonObject o : doc.as<JsonArray>()) {
    const char *eid = o["entity_id"] | "";
    for (uint8_t i = 0; i < deviceCount; i++) {
      DeviceInfo &d = devices[i];
      if (strcmp(d.entityId, eid) != 0) continue;
      const char *st = o["state"] | "";
      d.known = !strcmp(st, "on") || !strcmp(st, "off");
      d.on = !strcmp(st, "on");
      d.dimmable = o["dimmable"] | false;
      d.timerAt = o["timer"] | 0u;
      // Tijdens het dimmen niet terugspringen naar een oudere waarde.
      if ((int32_t)(now - d.localUntil) >= 0 && o["brightness"].is<int>())
        d.bright = constrain(o["brightness"].as<int>(), 1, 100);
      break;
    }
  }
  statesFresh = true;
  return true;
}

void energyParse(const char *json) {
  JsonDocument doc;
  if (deserializeJson(doc, json)) return;
  infoEnergy.powerW   = doc["power"] | NAN;
  infoEnergy.todayKwh = doc["today"] | NAN;
  infoEnergy.valid    = true;
}

void climateParse(const char *json) {
  JsonDocument doc;
  if (deserializeJson(doc, json)) return;
  infoClimate.tempIn   = doc["temp"]     | NAN;
  infoClimate.humidity = doc["humidity"] | NAN;
  infoClimate.tempOut  = doc["outside"]  | NAN;
  infoClimate.valid    = true;
}

void mediaParse(const char *json) {
  JsonDocument doc;
  if (deserializeJson(doc, json)) return;
  const char *st = doc["state"] | "idle";
  infoMedia.playing = !strcmp(st, "playing") || !strcmp(st, "buffering");
  infoMedia.active  = infoMedia.playing || !strcmp(st, "paused");
  copyText(infoMedia.title,  doc["title"]  | "", sizeof(infoMedia.title));
  copyText(infoMedia.artist, doc["artist"] | "", sizeof(infoMedia.artist));
  if ((int32_t)(millis() - infoMedia.localUntil) >= 0)
    infoMedia.volume = doc["volume"].is<int>() ? constrain(doc["volume"].as<int>(), 0, 100) : -1;
  infoMedia.valid = true;
}

void notifyParse(const char *json) {
  JsonDocument doc;
  if (!*json || deserializeJson(doc, json)) {
    infoNotify.valid = false;
    return;
  }
  copyText(infoNotify.title, doc["title"]   | "Melding", sizeof(infoNotify.title));
  copyText(infoNotify.msg,   doc["message"] | "", sizeof(infoNotify.msg));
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
    // Alleen lampen en schakelaars; nooit sloten, alarmen of automatiseringen.
    if (!id || (strncmp(id, "light.", 6) && strncmp(id, "switch.", 7)) || strlen(id) >= sizeof(next[0].entityId) || !name) return false;
    for (uint8_t i = 0; i < count; i++) if (!strcmp(next[i].entityId, id)) return false;
    strlcpy(next[count].entityId, id, sizeof(next[count].entityId));
    copyText(next[count].name, name, sizeof(next[count].name));
    count++;
  }
  for (uint8_t i = 0; i < MAX_FAVORITES; i++) {
    int v = fav[i] | -2;
    if (v < -1 || v >= count) return false;
    nextFav[i] = v;
  }
  // Standen van lampen die blijven, meenemen.
  for (uint8_t i = 0; i < count; i++)
    for (uint8_t j = 0; j < deviceCount; j++)
      if (!strcmp(next[i].entityId, devices[j].entityId)) {
        char name[sizeof(next[i].name)];
        memcpy(name, next[i].name, sizeof(name));
        next[i] = devices[j];
        memcpy(next[i].name, name, sizeof(name));
      }
  memcpy(devices, next, sizeof(devices));
  memcpy(favorites, nextFav, sizeof(favorites));
  deviceCount = count;
  devicesSaveNvs();
  return true;
}
