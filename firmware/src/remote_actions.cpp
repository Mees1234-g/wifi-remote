#include "remote_actions.h"
#include "remote_devices.h"
#include "remote_clock.h"
#include "remote_ha.h"
#include "remote_matter.h"
#include "remote_options.h"
#include "remote_shelly.h"
#include "remote_vexon.h"
#include "remote_ui.h"
#include "remote_wlan.h"
#include <ArduinoJson.h>

static const uint32_t WAIT_CONNECT_MS = 20000;
static const uint32_t WAIT_ACK_MS = 8000;
static const uint32_t SEND_EVERY_MS = 250;     // bij dimmen en volume niet elke stap versturen
static const uint32_t LOCAL_MS = 2500;

struct Cmd {
  bool used, sent, announce;
  bool direct;           // VEXON niet bereikbaar: rechtstreeks naar de Shelly
  bool blind;            // via Bluetooth: geen bevestiging mogelijk
  uint16_t id;
  int8_t dev;            // -1 = geen lamp
  int32_t value;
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

static Kind kindOf(int dev) { return dev >= 0 && dev < deviceCount ? devicesKind(devices[dev].entityId) : Kind::Ha; }

// Een Shelly in VEXON heeft daar zijn MAC-adres als naam. Kennen we hem ook zelf, dan kan het rechtstreeks.
static bool shellyId(uint8_t dev, char *out, size_t size) {
  const DeviceInfo &d = devices[dev];
  Kind kind = kindOf(dev);
  if (kind == Kind::Shelly) strlcpy(out, d.entityId, size);
  if (kind == Kind::Shelly) return true;
  if (kind != Kind::Vexon || !options.shelly || strlen(d.entityId) != 20) return false;
  char mac[13] = "";
  for (int i = 0; i < 12; i++) mac[i] = tolower((unsigned char)d.entityId[6 + i]);
  snprintf(out, size, "shelly/%s/%s%c", mac, d.dimmable ? "light" : "relay", d.entityId[19]);
  return shellyKnown(out);
}
bool actDirect(uint8_t dev) {
  char id[48];
  return kindOf(dev) == Kind::Vexon && shellyId(dev, id, sizeof(id));
}
bool actCanTimer(uint8_t dev) {
  Kind k = kindOf(dev);
  return k == Kind::Ha || k == Kind::Shelly || actDirect(dev);
}
static bool isShelly(int dev) { return kindOf(dev) == Kind::Shelly || (dev >= 0 && dev < deviceCount && actDirect(dev)); }

static Cmd *add(const char *action, int dev, int32_t value, const char *ok = "") {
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
  if (kindOf(dev) == Kind::Matter) {
    Cmd *c = add("press", dev, 0);
    if (c) c->announce = true;
    return;
  }
  bool sure = devices[dev].fresh && devices[dev].known;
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

static int seekBy = 0;
static uint32_t seekAt = 0;
void actSeek(int seconds) {
  seekBy = constrain(seekBy + seconds, -900, 900);
  seekAt = millis();
}
int actSeeking() { return seekBy; }

static uint32_t timerPlan[MAX_DEVICES];      // verwachte eindtijd, tot de Shelly hem zelf meldt

static void shellyTimer(uint8_t dev, uint32_t seconds, const char *ok) {
  uint32_t now = clockEpoch();
  timerPlan[dev] = now ? now + seconds : 0;
  add("timer_off_in", dev, seconds, ok);
}

void actTimerIn(uint8_t dev, uint16_t minutes) {
  char ok[36];
  int now = clockMinutes();
  if (now >= 0) snprintf(ok, sizeof(ok), "Gaat uit om %02d:%02d", (now + minutes) / 60 % 24, (now + minutes) % 60);
  else strlcpy(ok, "Timer gestart", sizeof(ok));
  if (isShelly(dev)) shellyTimer(dev, minutes * 60UL, ok);
  else add("timer_off_in", dev, minutes, ok);
}

void actTimerAt(uint8_t dev, uint16_t m) {
  char ok[36];
  snprintf(ok, sizeof(ok), "Gaat uit om %02u:%02u", m / 60, m % 60);
  if (!isShelly(dev)) add("timer_off_at", dev, m, ok);
  else if (uint32_t at = clockNext(m)) shellyTimer(dev, at - clockEpoch(), ok);
  else uiToast("Klok nog onbekend");
}

void actTimerStop(uint8_t dev) { add("timer_cancel", dev, 0, "Timer gestopt"); }
void actMedia(const char *action) { add(action, -1, 0); }

static bool transmit(const Cmd &c) {
  JsonDocument doc;
  doc["id"] = c.id;
  doc["action"] = c.action;
  doc["entity_id"] = c.target;
  if (!strcmp(c.action, "brightness") || !strcmp(c.action, "volume_set")) doc["percent"] = c.value;
  if (!strcmp(c.action, "media_seek_by")) doc["seconds"] = c.value;
  if (!strcmp(c.action, "timer_off_in")) doc["minutes"] = c.value;
  if (!strcmp(c.action, "timer_off_at")) {
    char t[24];
    snprintf(t, sizeof(t), "%02d:%02d", c.value / 60, c.value % 60);
    doc["time"] = t;
  }
  String out;
  serializeJson(doc, out);
  return haPublish("/cmd", out.c_str());
}

static bool is(const Cmd &c, const char *action) { return !strcmp(c.action, action); }

static void done(Cmd &c, bool ok, const char *why = "", bool sure = false) {
  c.used = false;
  devicesDirty = true;
  if (!ok) {
    uiToast(why[0] ? why : "Dat is niet gelukt");
    return;
  }
  if (c.dev >= 0 && c.dev < deviceCount) {
    DeviceInfo &d = devices[c.dev];
    bool on = is(c, "turn_on"), off = is(c, "turn_off");
    if (is(c, "press")) {
      char msg[40];
      snprintf(msg, sizeof(msg), "%s gedrukt", devName(c.dev));
      uiToast(msg);
      return;
    }
    if (c.blind) {                       // niet zeker: laat dat ook zien
      if (is(c, "toggle")) d.on = !d.on;
      if (on || is(c, "brightness")) d.on = true;
      if (off) d.on = false;
      if (is(c, "timer_cancel") || (is(c, "toggle") && !d.on)) d.timerAt = 0;
      if (is(c, "timer_off_in")) d.timerAt = timerPlan[c.dev];
      d.fresh = false;
      if (is(c, "brightness")) return;
      char msg[40];
      snprintf(msg, sizeof(msg), "%s: verstuurd", devName(c.dev));
      uiToast(msg);
      return;
    }
    if (on || is(c, "brightness")) devicesSetOn(c.dev, true, sure);
    if (off) devicesSetOn(c.dev, false, sure);
    if (off || is(c, "timer_cancel")) d.timerAt = 0;
    if (is(c, "timer_off_in") && isShelly(c.dev)) d.timerAt = timerPlan[c.dev];
    if (c.announce) {
      char msg[40];
      snprintf(msg, sizeof(msg), "%s %s", devName(c.dev), on ? "aan" : off ? "uit" : "omgezet");
      uiToast(msg);
    } else if (on && d.dimmable) uiHintMore();
  }
  if (c.ok[0]) uiToast(c.ok);
}

void actAck(const char *json) {
  JsonDocument doc;
  if (deserializeJson(doc, json)) return;
  uint32_t id = doc["id"] | 0u;
  for (Cmd &c : cmds)
    if (c.used && c.sent && c.id == id) {
      // Vanaf integratie 0.3.0 wacht Home Assistant tot de lamp echt om is en zegt hij dat erbij.
      // Oudere versies bevestigen vaak al eerder: hun "state" kan nog de oude zijn en tellen we niet.
      bool ok = doc["ok"] | false, told = doc["confirmed"].is<bool>(), sure = doc["confirmed"] | false;
      const char *state = doc["state"] | "";
      bool turn = is(c, "turn_on") || is(c, "turn_off");
      if (ok && told && !sure && turn && c.dev >= 0) {
        if (!strcmp(state, "on") || !strcmp(state, "off")) devicesSetOn(c.dev, !strcmp(state, "on"), true);
        char msg[40];
        snprintf(msg, sizeof(msg), "%s reageert niet", devName(c.dev));
        c.used = false;
        uiToast(msg);
      } else done(c, ok, doc["why"] | "", sure && turn);
    }
}

void actDone(uint16_t id, bool ok, const char *why, bool unreached) {
  for (Cmd &c : cmds) {
    if (!c.used || !c.sent || c.id != id) continue;
    if (!ok && unreached && !c.direct && actDirect(c.dev)) {     // VEXON is weg: zelfde opdracht rechtstreeks
      c.sent = false;
      c.direct = true;
      c.at = millis();
    } else done(c, ok, why);
  }
}

bool actWantsNet(char *ssid, char *pass) {
  const Cmd *first = nullptr;
  for (const Cmd &c : cmds)
    if (c.used && !c.sent && c.dev >= 0 && (!first || (int16_t)(c.id - first->id) < 0)) first = &c;
  char id[48];
  return first && shellyId(first->dev, id, sizeof(id)) && shellyNeedsNet(id, devices[first->dev].route, ssid, pass);
}

// Een Shelly krijgt pas een nieuwe helderheid als hij de vorige heeft verwerkt.
static bool dimming(int dev) {
  for (Cmd &c : cmds) if (c.used && c.dev == dev && is(c, "brightness")) return true;
  return false;
}

// Verstuurt één opdracht. Wait = nog geen verbinding, later opnieuw proberen.
enum class Sent : uint8_t { Yes, Wait };

static Sent sendOne(Cmd &c, uint32_t now) {
  Kind kind = kindOf(c.dev);
  if (kind == Kind::Matter) {
    if (!matterPress(devices[c.dev].entityId[7] - '0')) return Sent::Wait;
    c.sent = true;
    done(c, true);
    return Sent::Yes;
  }
  bool timer = !strncmp(c.action, "timer_", 6);
  bool direct = kind == Kind::Shelly || c.direct;
  if (kind == Kind::Vexon && !direct && actDirect(c.dev)) direct = timer || !wlanHome() || vexonDown();
  char id[48];
  Path path = Path::None;
  if (direct) {
    if (!shellyId(c.dev, id, sizeof(id)) || (path = shellyPath(id, devices[c.dev].route)) == Path::None) return Sent::Wait;
  } else if (kind == Kind::Vexon ? !wlanHome() || !vexonPaired() : !haConnected()) return Sent::Wait;

  if (is(c, "toggle") && c.dev >= 0 && path != Path::Ble) {
    // Gedrukt voordat de standen binnen waren: even wachten, dan weten we of het aan of uit wordt.
    const DeviceInfo &d = devices[c.dev];
    static uint16_t waitId = 0;
    static uint32_t waitSince = 0;
    if (waitId != c.id) waitId = c.id, waitSince = now;
    if (d.fresh && d.known) c.action = d.on ? "turn_off" : "turn_on";
    else if (!d.fresh && now - waitSince < 1500) return Sent::Wait;
  }
  c.blind = path == Path::Ble;
  // Zonder bevestiging kan de getoonde stand achterlopen: laat de Shelly zelf omzetten.
  if (c.blind && !devices[c.dev].fresh && !strncmp(c.action, "turn_", 5)) c.action = "toggle";
  bool ok = direct ? shellySend(c.id, id, path, c.action, c.value, devices[c.dev].timerAt)
          : kind == Kind::Vexon ? vexonSend(c.id, c.dev, c.action, c.value) : transmit(c);
  if (!ok) return Sent::Wait;
  c.sent = true;
  c.at = now;
  return Sent::Yes;
}

// Op volgorde per lamp; lampen met een andere verbinding wachten niet op elkaar.
static void sendWaiting(uint32_t now) {
  uint32_t blocked = 0, tried = 0;                // bit 31 = opdrachten zonder lamp (muziek)
  while (true) {
    Cmd *first = nullptr;
    for (Cmd &c : cmds)
      if (c.used && !c.sent && !(tried >> (&c - cmds) & 1) && (!first || (int16_t)(c.id - first->id) < 0)) first = &c;
    if (!first) return;
    tried |= 1u << (first - cmds);
    uint32_t bit = 1u << (first->dev < 0 ? 31 : first->dev);
    if (!(blocked & bit) && sendOne(*first, now) == Sent::Wait) blocked |= bit;
  }
}

void actLoop() {
  uint32_t now = millis();
  if (dimDev >= 0 && now - lastDim >= SEND_EVERY_MS && !(kindOf(dimDev) != Kind::Ha && dimming(dimDev))) {
    lastDim = now;
    if (dimDev < deviceCount) add("brightness", dimDev, devices[dimDev].bright);
    dimDev = -1;
  }
  if (volumeChanged && now - lastVolume >= SEND_EVERY_MS) {
    lastVolume = now;
    volumeChanged = false;
    add("volume_set", -1, infoMedia.volume);
  }
  if (seekAt && now - seekAt >= 400) {
    if (seekBy) add("media_seek_by", -1, seekBy);
    seekBy = 0;
    seekAt = 0;
  }
  devicesTick();
  sendWaiting(now);
  // De lamp meldt zelf al de gevraagde stand: zekerder dan een bevestiging, dus meteen klaar.
  for (Cmd &c : cmds) {
    if (!c.used || !c.sent || c.dev < 0 || c.dev >= deviceCount || kindOf(c.dev) != Kind::Ha) continue;
    const DeviceInfo &d = devices[c.dev];
    bool on = is(c, "turn_on");
    if ((on || is(c, "turn_off")) && d.known && d.reported == on && d.reportAt && (int32_t)(d.reportAt - c.at) > 0) done(c, true, "", true);
  }
  for (Cmd &c : cmds) {
    if (!c.used || now - c.at < (c.sent ? WAIT_ACK_MS : WAIT_CONNECT_MS)) continue;
    c.used = false;
    Kind k = kindOf(c.dev);
    uiToast(c.sent ? (k == Kind::Ha ? "Geen antwoord van HA" : "Geen antwoord") : !wlanConnected() ? "Geen wifi" : k == Kind::Matter ? "Geen Matter-hub"
            : k == Kind::Vexon ? "Geen VEXON" : k == Kind::Ha ? "Geen Home Assistant" : "Niet bereikbaar");
  }
}

bool actBusy() {
  if (dimDev >= 0 || volumeChanged || seekAt) return true;
  for (Cmd &c : cmds) if (c.used) return true;
  return false;
}

bool actPending(uint8_t dev) {
  for (Cmd &c : cmds)
    if (c.used && c.dev == dev && (!strncmp(c.action, "turn_", 5) || !strcmp(c.action, "toggle") || !strcmp(c.action, "press"))) return true;
  return false;
}

int actTarget(uint8_t dev) {
  for (Cmd &c : cmds) {
    if (!c.used || c.dev != dev) continue;
    if (is(c, "turn_on")) return 1;
    if (is(c, "turn_off")) return 0;
    if (is(c, "toggle")) return !devices[dev].on;
  }
  return -1;
}

void actReset() {
  for (Cmd &c : cmds) c.used = false;
  dimDev = -1;
}
