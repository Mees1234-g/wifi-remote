#include "remote_actions.h"
#include "remote_devices.h"
#include "remote_clock.h"
#include "remote_ha.h"
#include "remote_ui.h"
#include "remote_wlan.h"
#include <ArduinoJson.h>

static const uint32_t WAIT_CONNECT_MS = 15000;
static const uint32_t WAIT_ACK_MS = 8000;
static const uint32_t SEND_EVERY_MS = 250;     // bij dimmen en volume niet elke stap versturen
static const uint32_t LOCAL_MS = 2500;

struct Cmd {
  bool used, sent, announce;
  uint16_t id;
  int8_t dev;            // -1 = geen lamp
  int16_t value;
  const char *action;
  char target[48];
  char ok[36];
  uint32_t at;
};

static Cmd cmds[8];
static uint16_t nextId = 0;
static int8_t dimDev = -1;
static bool volumeChanged = false;
static uint32_t lastDim = 0, lastVolume = 0;

static Cmd *add(const char *action, int dev, int value, const char *ok = "") {
  for (Cmd &c : cmds) {
    if (c.used) continue;
    if (!nextId) nextId = random(1, 60000);   // na herstart geen oude bevestigingen verwarren
    c = {};
    c.used = true;
    c.id = nextId++;
    c.dev = dev;
    c.value = value;
    c.action = action;
    c.at = millis();
    strlcpy(c.target, dev >= 0 ? devices[dev].entityId : "media_player", sizeof(c.target));
    strlcpy(c.ok, ok, sizeof(c.ok));
    return &c;
  }
  uiToast("Even wachten...");
  return nullptr;
}

static const char *devName(uint8_t dev) { return devices[dev].name[0] ? devices[dev].name : devices[dev].entityId; }

void actSwitch(uint8_t dev, bool announce) {
  if (dev >= deviceCount || actPending(dev)) return;
  // Alleen "aan" of "uit" sturen als we de stand zeker weten; anders omzetten.
  bool sure = statesFresh && devices[dev].known;
  Cmd *c = add(!sure ? "toggle" : devices[dev].on ? "turn_off" : "turn_on", dev, 0);
  if (c) c->announce = announce;
}

void actDim(uint8_t dev, int step) {
  if (dev >= deviceCount) return;
  if (dimDev >= 0 && dimDev != dev) return;
  if (!devices[dev].bright) devices[dev].bright = 50;      // stand nog onbekend
  devices[dev].bright = constrain((int)devices[dev].bright + step, 5, 100);
  devices[dev].localUntil = millis() + LOCAL_MS;
  dimDev = dev;
}

void actVolume(int step) {
  if (infoMedia.volume < 0) {                 // speler geeft geen volume door
    actMedia(step > 0 ? "volume_up" : "volume_down");
    return;
  }
  infoMedia.volume = constrain(infoMedia.volume + step, 0, 100);
  infoMedia.localUntil = millis() + LOCAL_MS;
  volumeChanged = true;
}

void actTimerIn(uint8_t dev, uint16_t minutes) {
  char ok[36];
  int now = clockMinutes();
  if (now >= 0) snprintf(ok, sizeof(ok), "Gaat uit om %02d:%02d", (now + minutes) / 60 % 24, (now + minutes) % 60);
  else strlcpy(ok, "Timer gestart", sizeof(ok));
  add("timer_off_in", dev, minutes, ok);
}

void actTimerAt(uint8_t dev, uint16_t m) {
  char ok[36];
  snprintf(ok, sizeof(ok), "Gaat uit om %02u:%02u", m / 60, m % 60);
  add("timer_off_at", dev, m, ok);
}

void actTimerStop(uint8_t dev) { add("timer_cancel", dev, 0, "Timer gestopt"); }
void actMedia(const char *action) { add(action, -1, 0); }

static bool transmit(const Cmd &c) {
  JsonDocument doc;
  doc["id"] = c.id;
  doc["action"] = c.action;
  doc["entity_id"] = c.target;
  if (!strcmp(c.action, "brightness") || !strcmp(c.action, "volume_set")) doc["percent"] = c.value;
  if (!strcmp(c.action, "timer_off_in")) doc["minutes"] = c.value;
  if (!strcmp(c.action, "timer_off_at")) {
    char t[8];
    snprintf(t, sizeof(t), "%02d:%02d", c.value / 60, c.value % 60);
    doc["time"] = t;
  }
  String out;
  serializeJson(doc, out);
  return haPublish("/cmd", out.c_str());
}

static void done(Cmd &c, bool ok, const char *state = "") {
  c.used = false;
  if (!ok) {
    uiToast("Dat is niet gelukt");
    return;
  }
  if (c.dev >= 0 && c.dev < deviceCount) {
    DeviceInfo &d = devices[c.dev];
    if (!strcmp(c.action, "turn_on")) d.on = true;
    if (!strcmp(c.action, "turn_off")) d.on = false, d.timerAt = 0;
    if (!strcmp(c.action, "timer_cancel")) d.timerAt = 0;
    if (!strcmp(c.action, "brightness")) d.on = true;
    bool told = !strcmp(state, "on") || !strcmp(state, "off");   // HA meldt de nieuwe stand
    if (told) d.on = !strcmp(state, "on");
    if (c.announce) {
      char msg[36];
      if (!told && !strcmp(c.action, "toggle")) snprintf(msg, sizeof(msg), "%s omgezet", devName(c.dev));
      else snprintf(msg, sizeof(msg), "%s %s", devName(c.dev), d.on ? "aan" : "uit");
      uiToast(msg);
    } else if (c.action[0] == 't' && c.action[1] != 'i' && d.on && d.dimmable) uiHintMore();
  }
  if (c.ok[0]) uiToast(c.ok);
}

void actAck(const char *json) {
  JsonDocument doc;
  if (deserializeJson(doc, json)) return;
  uint32_t id = doc["id"] | 0u;
  for (Cmd &c : cmds)
    if (c.used && c.sent && c.id == id) done(c, doc["ok"] | false, doc["state"] | "");
}

void actLoop() {
  uint32_t now = millis();
  if (dimDev >= 0 && now - lastDim >= SEND_EVERY_MS) {
    lastDim = now;
    if (dimDev < deviceCount) add("brightness", dimDev, devices[dimDev].bright);
    dimDev = -1;
  }
  if (volumeChanged && now - lastVolume >= SEND_EVERY_MS) {
    lastVolume = now;
    volumeChanged = false;
    add("volume_set", -1, infoMedia.volume);
  }
  bool online = haConnected();
  // Op volgorde versturen: de oudste eerst.
  while (online) {
    Cmd *first = nullptr;
    for (Cmd &c : cmds)
      if (c.used && !c.sent && (!first || (int16_t)(c.id - first->id) < 0)) first = &c;
    if (!first || !transmit(*first)) break;
    first->sent = true;
    first->at = now;
  }
  for (Cmd &c : cmds) {
    if (!c.used || now - c.at < (c.sent ? WAIT_ACK_MS : WAIT_CONNECT_MS)) continue;
    c.used = false;
    uiToast(c.sent ? "Geen antwoord" : wlanConnected() ? "Geen Home Assistant" : "Geen wifi");
  }
}

bool actBusy() {
  if (dimDev >= 0 || volumeChanged) return true;
  for (Cmd &c : cmds) if (c.used) return true;
  return false;
}

bool actPending(uint8_t dev) {
  for (Cmd &c : cmds)
    if (c.used && c.dev == dev && (!strncmp(c.action, "turn_", 5) || !strcmp(c.action, "toggle"))) return true;
  return false;
}

void actReset() {
  for (Cmd &c : cmds) c.used = false;
  dimDev = -1;
}
