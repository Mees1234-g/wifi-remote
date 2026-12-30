#include "remote_devices.h"
#include "remote_shelly.h"
#include <Preferences.h>
#include <ArduinoJson.h>

DeviceInfo devices[MAX_DEVICES];
uint8_t    deviceCount = 0;
bool       devicesDirty = false;
int8_t     favorites[MAX_FAVORITES] = {-1, -1, -1, -1};
InfoEnergy  infoEnergy;
InfoClimate infoClimate;
InfoMedia   infoMedia;
InfoNotify  infoNotify;

// Laatst bekende standen, zodat het scherm na het wakker worden meteen klopt.
struct RtcStates {
  uint32_t magic;
  uint8_t count, features;
  uint32_t on, known, dimmable;
  uint8_t bright[MAX_DEVICES];
  uint32_t timerAt[MAX_DEVICES];
};
RTC_DATA_ATTR static RtcStates rtcStates;
static const uint32_t STATES_MAGIC = 0x57A7EA01;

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
    snprintf(k, sizeof(k), "r%u", i);
    devices[i].route = dp.getUChar(k, ROUTE_AUTO);
    snprintf(k, sizeof(k), "g%u", i);
    devices[i].group = dp.getUChar(k, devicesGroupFor(devices[i].entityId));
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
    snprintf(k, sizeof(k), "r%u", i);
    if (i < deviceCount) dp.putUChar(k, devices[i].route);
    else                 dp.remove(k);
    snprintf(k, sizeof(k), "g%u", i);
    if (i < deviceCount) dp.putUChar(k, devices[i].group);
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
    rtcStates.on |= (uint32_t)devices[i].on << i;
    rtcStates.known |= (uint32_t)devices[i].known << i;
    rtcStates.dimmable |= (uint32_t)devices[i].dimmable << i;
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

bool devicesIsShelly(const char *id) {
  return strlen(id) == 26 && !strncmp(id, "shelly/", 7) && strspn(id + 7, "0123456789abcdef") == 12 &&
         (!strncmp(id + 19, "/light", 6) || !strncmp(id + 19, "/relay", 6)) && id[25] >= '0' && id[25] <= '9';
}

Kind devicesKind(const char *id) {
  if (!strncmp(id, "light.", 6) || !strncmp(id, "switch.", 7)) return Kind::Ha;
  if (devicesIsShelly(id)) return Kind::Shelly;
  size_t n = strlen(id);
  if (!strncmp(id, "matter/", 7) && n == 8 && id[7] >= '1' && id[7] <= '4') return Kind::Matter;
  if (!strncmp(id, "vexon/", 6) && n >= 9 && n < sizeof(DeviceInfo::entityId) && id[n - 2] == '/' && id[n - 1] >= '0' && id[n - 1] <= '9' &&
      strspn(id + 6, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.:-") == n - 8) return Kind::Vexon;
  return Kind::None;
}

// Schakelaars en stekkers zijn meestal apparaten; op de webpagina is het per stuk te kiezen.
uint8_t devicesGroupFor(const char *id) {
  return !strncmp(id, "switch.", 7) || (devicesIsShelly(id) && id[20] == 'r') ? GROUP_DEVICE : GROUP_LAMP;
}

void devicesReport(DeviceInfo &d, bool known, bool on, bool dimmable, int bright, uint32_t timerAt) {
  d.known = known;
  d.fresh = true;
  d.reportAt = millis();
  d.reported = on;
  d.hasReport = d.wantUntil && on != d.on;
  if (!d.hasReport) d.on = on;
  devicesDirty = true;
  // Een stand zonder helderheid (vaak vlak na het dimmen) maakt een lamp niet ineens ondimbaar.
  if (dimmable) d.dimmable = true;
  d.timerAt = timerAt;
  // Tijdens het dimmen niet terugspringen naar een oudere waarde.
  if (bright > 0 && (int32_t)(millis() - d.localUntil) >= 0) d.bright = min(bright, 100);
}

bool devicesParseStates(const char *json) {
  JsonDocument doc;
  if (deserializeJson(doc, json) || !doc.is<JsonArray>()) return false;
  for (JsonObject o : doc.as<JsonArray>()) {
    const char *eid = o["entity_id"] | "";
    for (uint8_t i = 0; i < deviceCount; i++) {
      DeviceInfo &d = devices[i];
      if (strcmp(d.entityId, eid) != 0) continue;
      const char *st = o["state"] | "";
      bool on = !strcmp(st, "on");
      devicesReport(d, on || !strcmp(st, "off"), on, o["dimmable"] | false, o["brightness"] | 0, o["timer"] | 0u);
      break;
    }
  }
  for (uint8_t i = 0; i < deviceCount; i++)
    if (devicesKind(devices[i].entityId) == Kind::Ha) devices[i].fresh = true;
  return true;
}

void devicesSetOn(uint8_t i, bool on, bool sure) {
  devices[i].on = on;
  devices[i].hasReport = false;
  devices[i].wantUntil = sure ? 0 : max<uint32_t>(1, millis() + 3000);
  devicesDirty = true;
}

void devicesTick() {
  for (uint8_t i = 0; i < deviceCount; i++) {
    DeviceInfo &d = devices[i];
    if (!d.wantUntil || (int32_t)(millis() - d.wantUntil) < 0) continue;
    d.wantUntil = 0;
    if (d.hasReport) d.on = d.reported;
    devicesDirty = true;
    d.hasReport = false;
  }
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
  JsonArray names = doc["names"].to<JsonArray>();
  JsonArray fav = doc["favorites"].to<JsonArray>();
  int8_t place[MAX_DEVICES], n = 0;
  for (uint8_t i = 0; i < deviceCount; i++) {
    place[i] = -1;
    if (devicesKind(devices[i].entityId) != Kind::Ha) continue;
    place[i] = n++;
    arr.add(devices[i].entityId);
    names.add(devices[i].name);
  }
  for (uint8_t i = 0; i < MAX_FAVORITES; i++) fav.add(favorites[i] < 0 ? -1 : place[favorites[i]]);
  String out;
  serializeJson(doc, out);
  return out;
}

bool devicesApplyConfig(const char *json, bool fromHa) {
  JsonDocument doc;
  if (deserializeJson(doc, json)) return false;
  JsonArray entities = doc["entities"].as<JsonArray>();
  JsonArray names = doc["names"].as<JsonArray>();
  JsonArray fav = doc["favorites"].as<JsonArray>();
  if (entities.isNull() || names.isNull() || fav.isNull() ||
      entities.size() > MAX_DEVICES || names.size() != entities.size() ||
      fav.size() != MAX_FAVORITES) return false;
  static DeviceInfo next[MAX_DEVICES];
  memset(next, 0, sizeof(next));
  int8_t nextFav[MAX_FAVORITES];
  uint8_t count = 0, ha = 0;
  bool keepGroup[MAX_DEVICES] = {};          // geen keuze meegestuurd (Home Assistant): laten zoals het was
  for (JsonVariant value : entities) {
    const char *id = value.as<const char *>();
    const char *name = names[count].as<const char *>();
    if (!id || !name || strlen(id) >= sizeof(next[0].entityId)) return false;
    // Alleen lampen en schakelaars; nooit sloten, alarmen of automatiseringen.
    Kind kind = devicesKind(id);
    if (kind == Kind::None || (fromHa && kind != Kind::Ha)) return false;
    if (kind == Kind::Ha && ++ha > MAX_HA_DEVICES) return false;
    if (kind == Kind::Shelly && !shellyKnown(id)) return false;
    for (uint8_t i = 0; i < count; i++) if (!strcmp(next[i].entityId, id)) return false;
    strlcpy(next[count].entityId, id, sizeof(next[count].entityId));
    copyText(next[count].name, name, sizeof(next[count].name));
    int route = doc["routes"][count] | 0;
    next[count].route = route >= ROUTE_AUTO && route <= ROUTE_BLE ? route : ROUTE_AUTO;
    int group = doc["groups"][count] | -1;
    bool chosen = group == GROUP_LAMP || group == GROUP_DEVICE;
    next[count].group = chosen ? group : devicesGroupFor(id);
    keepGroup[count] = !chosen;
    count++;
  }
  for (uint8_t i = 0; i < MAX_FAVORITES; i++) {
    int v = fav[i] | -2;
    if (v < -1 || v >= count) return false;
    nextFav[i] = v;
  }
  // Home Assistant kent alleen zijn eigen lampen: de rest houdt zijn plek en sneltoets.
  if (fromHa)
    for (uint8_t j = 0; j < deviceCount; j++) {
      if (devicesKind(devices[j].entityId) == Kind::Ha) continue;
      if (count >= MAX_DEVICES) return false;
      for (uint8_t f = 0; f < MAX_FAVORITES; f++) if (favorites[f] == j && nextFav[f] < 0) nextFav[f] = count;
      next[count++] = devices[j];
    }
  // Standen van lampen die blijven, meenemen.
  for (uint8_t i = 0; i < count; i++)
    for (uint8_t j = 0; j < deviceCount; j++)
      if (!strcmp(next[i].entityId, devices[j].entityId)) {
        char name[sizeof(next[i].name)];
        memcpy(name, next[i].name, sizeof(name));
        uint8_t route = next[i].route, group = keepGroup[i] ? devices[j].group : next[i].group;
        next[i] = devices[j];
        next[i].route = route;
        next[i].group = group;
        memcpy(next[i].name, name, sizeof(name));
      }
  memcpy(devices, next, sizeof(devices));
  memcpy(favorites, nextFav, sizeof(favorites));
  deviceCount = count;
  devicesSaveNvs();
  return true;
}
