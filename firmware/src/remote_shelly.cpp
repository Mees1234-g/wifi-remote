#include "remote_shelly.h"
#include "remote_actions.h"
#include "remote_ble.h"
#include "remote_clock.h"
#include "remote_devices.h"
#include "remote_http.h"
#include "remote_options.h"
#include "remote_wlan.h"
#include <ArduinoJson.h>
#include <Preferences.h>
#include <SHA2Builder.h>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <vector>
#ifdef ESP_PLATFORM
#include <esp_random.h>
#include <mdns.h>
#else
#include <thread>
uint32_t esp_random();
#endif

static const uint8_t MAX_HOSTS = 16;
static const uint32_t POLL_MS = 4000;            // zo vaak de echte stand ophalen
static const uint32_t POLL_MISSING_MS = 12000;   // niet bereikbaar: minder vaak proberen
static const uint32_t VERIFY_MS = 600000;
static const uint32_t REFIND_MS = 60000;
#ifndef SHELLY_NET
#define SHELLY_NET "192.168.33."               // vast bij elke Shelly; hij is zelf .1
#endif

namespace {                                      // eigen soorten: remote_vexon.cpp heeft dezelfde namen
enum class Err : uint8_t { Ok, Offline, Auth, Https, Other, Refused, LampOff };

struct Host {
  char mac[13];
  char ip[16];
  char pass[65];
  char model[24];
  uint8_t gen;           // 1 = Gen1, anders 2 of hoger
  uint32_t verifiedAt;   // 0 = nog controleren of dit adres echt deze Shelly is
  bool ble;              // script voor Bluetooth staat erop
  bool main;             // hoofd-Shelly: zijn netwerk is er ook voor de Gen1-dimmers
  char apSsid[33];       // eigen netwerk van deze Shelly
  char netIp[16];        // adres op het netwerk van de hoofd-Shelly
};
struct Lamp { bool light; uint8_t ch; };
struct State { bool valid, on; int bright; uint32_t timer; };   // bright -1 = niet dimbaar
struct Channel { char id[32]; String name; };
struct Found { String ip, name, tail; };

enum class What : uint8_t { Command, Status, Find, Probe, Ble, Net, Sweep };
struct Job {
  What what;
  Host host;
  Lamp lamp;
  char id[48];
  uint16_t cmdId;
  const char *action;
  int32_t value;
  uint32_t timerLeft;
  std::string text;      // script of netwerknaam
};
struct Result {
  What what;
  Err err;
  char id[48];
  uint16_t cmdId;
  bool verified;
  State state;
  Host host;
  std::vector<Channel> channels;
  std::vector<Found> found;
};
}

// ── Shelly's die we kennen (alleen de hoofdtaak komt hieraan) ──
static Host hosts[MAX_HOSTS];
static uint8_t hostCount = 0;
static Preferences sp;
static String netPass;                    // wachtwoord van de Shelly-netwerken, door ons bedacht

static Host *hostByMac(const char *mac) {
  for (uint8_t i = 0; i < hostCount; i++)
    if (!strncmp(hosts[i].mac, mac, 12)) return &hosts[i];
  return nullptr;
}

static bool parseId(const char *id, Lamp &lamp) {
  if (!devicesIsShelly(id)) return false;
  lamp.light = !strncmp(id + 20, "light", 5);
  lamp.ch = id[25] - '0';
  return true;
}

static void save() {
  sp.begin("shelly", false);
  sp.clear();
  sp.putUChar("cnt", hostCount);
  sp.putString("net", netPass);
  for (uint8_t i = 0; i < hostCount; i++) {
    char k[8];
    auto put = [&](char c, const char *v) {
      snprintf(k, sizeof(k), "%c%u", c, i);
      sp.putString(k, v);
    };
    put('m', hosts[i].mac);
    put('i', hosts[i].ip);
    put('p', hosts[i].pass);
    put('t', hosts[i].model);
    put('s', hosts[i].apSsid);
    put('n', hosts[i].netIp);
    snprintf(k, sizeof(k), "b%u", i);
    sp.putUChar(k, hosts[i].ble | hosts[i].main << 1);
    snprintf(k, sizeof(k), "g%u", i);
    sp.putUChar(k, hosts[i].gen);
  }
  sp.end();
}

void shellyLoad() {
  hostCount = 0;
  if (!sp.begin("shelly", true)) return;
  uint8_t n = min<uint8_t>(sp.getUChar("cnt", 0), MAX_HOSTS);
  for (uint8_t i = 0; i < n; i++) {
    Host &h = hosts[i];
    h = {};
    char k[8];
    auto get = [&](char c, char *to, size_t size) {
      snprintf(k, sizeof(k), "%c%u", c, i);
      strlcpy(to, sp.getString(k, "").c_str(), size);
    };
    get('m', h.mac, sizeof(h.mac));
    get('i', h.ip, sizeof(h.ip));
    get('p', h.pass, sizeof(h.pass));
    get('t', h.model, sizeof(h.model));
    get('s', h.apSsid, sizeof(h.apSsid));
    get('n', h.netIp, sizeof(h.netIp));
    snprintf(k, sizeof(k), "b%u", i);
    uint8_t flags = sp.getUChar(k, 0);
    h.ble = flags & 1;
    h.main = flags & 2;
    snprintf(k, sizeof(k), "g%u", i);
    h.gen = sp.getUChar(k, 1);
  }
  hostCount = n;
  netPass = sp.getString("net", "");
  sp.end();
}

void shellyClear() {
  hostCount = 0;
  netPass = "";
  save();
}

bool shellyKnown(const char *id) {
  Lamp lamp;
  return parseId(id, lamp) && hostByMac(id + 7);
}

static bool hostUsed(const Host &h) {
  for (uint8_t i = 0; i < deviceCount; i++)
    if (!strncasecmp(devices[i].entityId + (devicesIsShelly(devices[i].entityId) ? 7 : 6), h.mac, 12)) return true;
  return h.main;
}

void shellyPrune() {
  uint8_t n = 0;
  for (uint8_t i = 0; i < hostCount; i++)
    if (hostUsed(hosts[i])) hosts[n++] = hosts[i];
  if (n == hostCount) return;
  hostCount = n;
  save();
}

// ── praten met één Shelly (draait in de netwerktaken) ──
static std::string sha(const std::string &s) {
  SHA256Builder b;
  b.begin();
  b.add((const uint8_t *)s.data(), s.size());
  b.calculate();
  return std::string(b.toString().c_str());
}

static std::string quoted(const std::string &header, const char *key) {
  std::string find = std::string(key) + "=\"";
  size_t p = header.find(find);
  if (p == std::string::npos) return "";
  p += find.size();
  size_t e = header.find('"', p);
  return e == std::string::npos ? "" : header.substr(p, e - p);
}

static std::string base64(const std::string &in) {
  static const char *ABC = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  for (size_t i = 0; i < in.size(); i += 3) {
    uint32_t v = 0;
    for (size_t j = 0; j < 3; j++) v = v << 8 | (i + j < in.size() ? (uint8_t)in[i + j] : 0);
    for (size_t j = 0; j < 4; j++) out += j <= in.size() - i ? ABC[v >> (18 - 6 * j) & 63] : '=';
  }
  return out;
}

static Err get(const Host &h, const char *path, std::string &body, const std::string *post = nullptr) {
  std::string auth;
  if (h.gen == 1 && h.pass[0]) auth = "Basic " + base64(std::string("admin:") + h.pass);
  HttpReply r = httpGet(h.ip, path, auth, post);
  if (r.code == 401 && h.gen != 1 && h.pass[0]) {
    std::string realm = quoted(r.authenticate, "realm"), nonce = quoted(r.authenticate, "nonce");
    if (realm.empty() || nonce.empty()) return Err::Auth;
    char cnonce[9];
    snprintf(cnonce, sizeof(cnonce), "%08lx", (unsigned long)esp_random());
    std::string answer = sha(sha("admin:" + realm + ":" + h.pass) + ":" + nonce + ":00000001:" + cnonce + ":auth:" +
                             sha(std::string(post ? "POST:" : "GET:") + path));
    auth = "Digest username=\"admin\", realm=\"" + realm + "\", nonce=\"" + nonce + "\", uri=\"" + path +
           "\", algorithm=SHA-256, qop=auth, nc=00000001, cnonce=\"" + cnonce + "\", response=\"" + answer + "\"";
    r = httpGet(h.ip, path, auth, post);
  }
  if (!r.code) return Err::Offline;
  if (r.code == 401) return Err::Auth;
  if (r.code >= 300 && r.code < 400) return Err::Https;    // "Enhanced Security" staat aan
  if (r.code != 200) return Err::Refused;
  body.swap(r.body);
  return Err::Ok;
}

// Wie zit er op dit adres? Dit antwoord geeft een Shelly altijd zonder wachtwoord.
static Err identify(Host &h, uint32_t connectMs = 1500) {
  HttpReply r = httpGet(h.ip, "/shelly", "", nullptr, connectMs);
  if (!r.code) return Err::Offline;
  if (r.code >= 300 && r.code < 400) return Err::Https;
  JsonDocument doc;
  if (r.code != 200 || deserializeJson(doc, r.body)) return Err::Other;
  const char *mac = doc["mac"] | "";
  if (strlen(mac) != 12 || strspn(mac, "0123456789abcdefABCDEF") != 12) return Err::Other;
  for (int i = 0; i < 12; i++) h.mac[i] = tolower((unsigned char)mac[i]);
  h.mac[12] = 0;
  h.gen = doc["gen"] | 1;
  static const char *const NAMES[][2] = {
    {"SHDM-1", "Dimmer 1"}, {"SHDM-2", "Dimmer 2"}, {"SHSW-1", "1"}, {"SHSW-PM", "1PM"}, {"SHSW-25", "2.5"},
    {"SHPLG-S", "Plug S"}, {"SHBDUO-1", "Duo"}, {"SHVIN-1", "Vintage"},
  };
  const char *model = h.gen == 1 ? doc["type"] | "?" : doc["app"] | "?";
  strlcpy(h.model, model, sizeof(h.model));
  for (auto &n : NAMES) if (!strcmp(model, n[0])) strlcpy(h.model, n[1], sizeof(h.model));
  return Err::Ok;
}

static bool parseState(const Job &j, const std::string &body, State &s) {
  JsonDocument doc;
  if (deserializeJson(doc, body)) return false;
  const char *key = j.host.gen == 1 ? "ison" : "output";
  if (!doc[key].is<bool>()) return false;
  s.on = doc[key];
  s.bright = j.lamp.light && doc["brightness"].is<float>() ? constrain((int)(doc["brightness"].as<float>() + 0.5f), 0, 100) : -1;
  s.timer = 0;
  if (s.on && j.host.gen == 1 && (doc["has_timer"] | false)) s.timer = max<uint32_t>(1, doc["timer_remaining"] | 0u);
  if (s.on && j.host.gen != 1 && doc["timer_duration"].is<float>()) {
    uint32_t len = doc["timer_duration"].as<float>(), now = clockEpoch();
    double end = doc["timer_started_at"].as<double>() + len;
    s.timer = now && end > now && end <= (double)now + len + 5 ? (uint32_t)(end - now) : max<uint32_t>(1, len);
  }
  s.valid = true;
  return true;
}

static Err status(const Job &j, State &s) {
  char path[64];
  if (j.host.gen == 1) snprintf(path, sizeof(path), "/%s/%u", j.lamp.light ? "light" : "relay", j.lamp.ch);
  else snprintf(path, sizeof(path), "/rpc/%s.GetStatus?id=%u", j.lamp.light ? "Light" : "Switch", j.lamp.ch);
  std::string body;
  Err e = get(j.host, path, body);
  if (e != Err::Ok) return e;
  return parseState(j, body, s) ? Err::Ok : Err::Refused;
}

// turn: "on", "off" of "toggle". bright en timer -1 = niet meesturen.
static Err set(const Job &j, const char *turn, int bright, long timer, State &s) {
  char path[128];
  bool one = j.host.gen == 1, flip = !strcmp(turn, "toggle");
  const char *kind = one ? j.lamp.light ? "light" : "relay" : j.lamp.light ? "Light" : "Switch";
  int n;
  if (one) n = snprintf(path, sizeof(path), "/%s/%u?turn=%s", kind, j.lamp.ch, turn);
  else if (flip) n = snprintf(path, sizeof(path), "/rpc/%s.Toggle?id=%u", kind, j.lamp.ch);
  else n = snprintf(path, sizeof(path), "/rpc/%s.Set?id=%u&on=%s", kind, j.lamp.ch, !strcmp(turn, "on") ? "true" : "false");
  if (bright >= 0) n += snprintf(path + n, sizeof(path) - n, "&brightness=%d", bright);
  if (timer >= 0) snprintf(path + n, sizeof(path) - n, "&%s=%ld", one ? "timer" : "toggle_after", timer);
  std::string body;
  Err e = get(j.host, path, body);
  if (e == Err::Ok && one) parseState(j, body, s);   // Gen1 stuurt meteen de nieuwe stand terug
  return e;
}

static Err command(const Job &j, State &s) {
  const char *a = j.action;
  if (!strcmp(a, "turn_on")) return set(j, "on", -1, -1, s);
  if (!strcmp(a, "turn_off")) return set(j, "off", -1, -1, s);
  if (!strcmp(a, "toggle")) {
    Err e = set(j, "toggle", -1, -1, s);
    if (e == Err::Ok && !s.valid) status(j, s);
    return e;
  }
  // Loopt er een timer, dan geven we die opnieuw mee: dimmen mag hem niet stoppen.
  if (!strcmp(a, "brightness")) return set(j, "on", j.value, j.timerLeft ? (long)j.timerLeft : -1, s);

  // Timers: eerst kijken of de lamp wel aan is, anders zou hij hierdoor aangaan.
  Err e = status(j, s);
  if (e != Err::Ok) return e;
  bool start = !strcmp(a, "timer_off_in");
  if (!s.on) return start ? Err::LampOff : Err::Ok;
  for (int attempt = 0; attempt < (start ? 1 : 2); attempt++) {
    if ((e = set(j, "on", -1, start ? j.value : attempt ? 0 : -1, s)) != Err::Ok) return e;
    if ((e = status(j, s)) != Err::Ok) return e;        // controleren of het echt gelukt is
    if ((s.timer != 0) == start) return Err::Ok;
  }
  return Err::Refused;
}

static Err channels(const Host &h, std::vector<Channel> &out) {
  std::string body;
  Err e = get(h, h.gen == 1 ? "/settings" : "/rpc/Shelly.GetConfig", body);
  if (e != Err::Ok) return e;
  JsonDocument filter, doc;
  String device;
  if (h.gen == 1) {
    filter["name"] = filter["mode"] = true;
    filter["lights"][0]["name"] = filter["relays"][0]["name"] = true;
  } else {
    filter["sys"]["device"]["name"] = true;
    filter["*"]["name"] = true;
  }
  if (deserializeJson(doc, body, DeserializationOption::Filter(filter))) return Err::Refused;

  auto add = [&](bool light, int ch, const char *name) {
    if (ch < 0 || ch > 9) return;
    Channel c;
    snprintf(c.id, sizeof(c.id), "shelly/%s/%s%d", h.mac, light ? "light" : "relay", ch);
    c.name = name ? name : "";
    out.push_back(c);
  };
  if (h.gen == 1) {
    device = doc["name"] | "";
    if (!strcmp(h.model, "SHRGBW2")) return Err::Ok;               // kleurenstrips werken anders
    int n = 0;
    for (JsonObject l : doc["lights"].as<JsonArray>()) add(true, n++, l["name"]);
    n = 0;
    if (strcmp(doc["mode"] | "", "roller"))                        // rolluiken nooit als lamp
      for (JsonObject r : doc["relays"].as<JsonArray>()) add(false, n++, r["name"]);
  } else {
    device = doc["sys"]["device"]["name"] | "";
    for (JsonPair p : doc.as<JsonObject>()) {
      const char *k = p.key().c_str();
      if (!strncmp(k, "light:", 6)) add(true, atoi(k + 6), p.value()["name"]);
      if (!strncmp(k, "switch:", 7)) add(false, atoi(k + 7), p.value()["name"]);
    }
  }
  if (!device.length()) device = h.model;
  for (size_t i = 0; i < out.size(); i++) {
    if (out[i].name.length()) continue;
    out[i].name = device;
    if (out.size() > 1) out[i].name += (" " + std::to_string(i + 1)).c_str();
  }
  return Err::Ok;
}

// ── klaarzetten voor gebruik zonder thuiswifi ──
static Err rpc(const Host &h, const char *method, JsonDocument &params, JsonDocument *answer = nullptr) {
  std::string body, reply;
  serializeJson(params, body);
  Err e = get(h, (std::string("/rpc/") + method).c_str(), reply, &body);
  if (e == Err::Ok && answer && deserializeJson(*answer, reply)) return Err::Refused;
  return e;
}

// Zet het script op de Shelly (text = de code), of haalt het weg (text leeg).
static Err bleInstall(const Host &h, const std::string &code) {
  JsonDocument none, list;
  none.to<JsonObject>();
  Err e = rpc(h, "Script.List", none, &list);
  if (e != Err::Ok) return e;
  int id = -1;
  for (JsonObject x : list["scripts"].as<JsonArray>()) if (!strcmp(x["name"] | "", bleScriptName())) id = x["id"] | -1;
  JsonDocument q, a;
  if (id >= 0) {
    q["id"] = id;
    rpc(h, "Script.Stop", q);
    if (code.empty()) return rpc(h, "Script.Delete", q);
  } else {
    if (code.empty()) return Err::Ok;
    q["name"] = bleScriptName();
    if ((e = rpc(h, "Script.Create", q, &a)) != Err::Ok) return e;
    id = a["id"] | -1;
    if (id < 0) return Err::Refused;
  }
  for (size_t at = 0; at < code.size(); at += 1024) {
    JsonDocument p;
    p["id"] = id;
    p["code"] = code.substr(at, 1024);
    p["append"] = at > 0;
    if ((e = rpc(h, "Script.PutCode", p)) != Err::Ok) return e;
  }
  JsonDocument c, s, b;
  // Tot firmware 2.0 heeft Bluetooth een eigen schakelaar. Nieuwere firmware kent hem niet meer: fout negeren.
  b["config"]["enable"] = true;
  rpc(h, "BLE.SetConfig", b);
  c["id"] = id;
  c["config"]["enable"] = true;               // ook starten na een stroomstoring
  if ((e = rpc(h, "Script.SetConfig", c)) != Err::Ok) return e;
  s["id"] = id;
  if ((e = rpc(h, "Script.Start", s)) != Err::Ok) return e;
  delay(800);
  JsonDocument st;
  if ((e = rpc(h, "Script.GetStatus", s, &st)) != Err::Ok) return e;
  return st["running"] | false ? Err::Ok : Err::Refused;
}

static std::string urlText(const char *in) {
  std::string out;
  char hex[4];
  for (; *in; in++) {
    if (isalnum((unsigned char)*in) || strchr("-_.", *in)) out += *in;
    else { snprintf(hex, sizeof(hex), "%%%02X", (uint8_t)*in); out += hex; }
  }
  return out;
}

// Gen2+: eigen netwerk aan met ons wachtwoord. Gen1: het netwerk van de hoofd-Shelly als reservewifi.
static Err netInstall(Host &h, const std::string &mainSsid, const char *pass) {
  if (h.gen == 1) {
    if (mainSsid.empty()) return Err::Refused;
    std::string reply, path = "/settings/sta1?enabled=true&ipv4_method=dhcp&ssid=" + urlText(mainSsid.c_str()) + "&key=" + urlText(pass);
    Err e = get(h, path.c_str(), reply);
    JsonDocument a;
    if (e != Err::Ok) return e;
    return !deserializeJson(a, reply) && (a["enabled"] | false) && mainSsid == (a["ssid"] | "") ? Err::Ok : Err::Refused;
  }
  JsonDocument q, none, a;
  JsonObject ap = q["config"]["ap"].to<JsonObject>();
  ap["enable"] = true;
  ap["is_open"] = false;
  ap["pass"] = pass;
  if (h.main) ap["range_extender"]["enable"] = true;
  Err e = rpc(h, "Wifi.SetConfig", q);
  none.to<JsonObject>();
  if (e == Err::Ok) e = rpc(h, "Wifi.GetConfig", none, &a);
  if (e != Err::Ok) return e;
  const char *ssid = a["ap"]["ssid"] | "";
  if (!*ssid || !(a["ap"]["enable"] | false) || (a["ap"]["is_open"] | true)) return Err::Refused;
  strlcpy(h.apSsid, ssid, sizeof(h.apSsid));
  return Err::Ok;
}

// Op het netwerk van de hoofd-Shelly delen Shelly's adressen uit vanaf .2: wie zit waar?
static void sweep(std::vector<Found> &out) {
  for (int i = 2; i <= 12; i++) {
    Host h = {};
    snprintf(h.ip, sizeof(h.ip), SHELLY_NET "%d", i);
    if (identify(h, 350) != Err::Ok) continue;
    Found f;
    f.ip = h.ip;
    f.tail = h.mac;
    out.push_back(f);
  }
}

#ifdef ESP_PLATFORM
static void find(std::vector<Found> &out) {
  for (const char *service : {"_shelly", "_http"}) {       // Gen2 en nieuwer, daarna Gen1
    mdns_result_t *list = nullptr;
    if (mdns_query_ptr(service, "_tcp", 2500, 40, &list) != ESP_OK) continue;
    for (mdns_result_t *r = list; r; r = r->next) {
      const char *name = r->hostname ? r->hostname : r->instance_name;
      if (!name || strncasecmp(name, "shelly", 6)) continue;
      uint32_t addr = 0;
      for (mdns_ip_addr_t *a = r->addr; a && !addr; a = a->next)
        if (a->addr.type == ESP_IPADDR_TYPE_V4) addr = a->addr.u_addr.ip4.addr;
      if (!addr && r->hostname) {
        esp_ip4_addr_t ip = {};
        if (mdns_query_a(r->hostname, 1000, &ip) == ESP_OK) addr = ip.addr;
      }
      if (!addr) continue;
      Found f;
      f.ip = IPAddress(addr).toString();
      f.name = name;
      const char *dash = strrchr(name, '-');
      f.tail = dash ? dash + 1 : "";
      f.tail.toLowerCase();
      bool twice = false;
      for (Found &o : out) twice |= o.ip == f.ip;
      if (!twice) out.push_back(f);
    }
    mdns_query_results_free(list);
  }
}
#else
void fakeFind(std::vector<std::pair<std::string, std::string>> &out);
static void find(std::vector<Found> &out) {
  std::vector<std::pair<std::string, std::string>> l;
  fakeFind(l);
  for (auto &p : l) {
    std::string tail = p.second.substr(p.second.rfind('-') + 1);
    for (char &c : tail) c = tolower(c);
    out.push_back({p.first, p.second, tail});
  }
}
#endif

static Result work(Job &j) {
  Result r = {};
  r.what = j.what;
  r.cmdId = j.cmdId;
  r.host = j.host;
  memcpy(r.id, j.id, sizeof(r.id));
  if (j.what == What::Find) {
    find(r.found);
    return r;
  }
  if (j.what == What::Probe) {
    r.err = identify(j.host);
    if (r.err == Err::Ok) r.err = channels(j.host, r.channels);
    r.host = j.host;
    return r;
  }
  if (j.what == What::Sweep) {
    sweep(r.found);
    return r;
  }
  // Is dit adres nog wel van deze Shelly? Anders zou na een nieuw IP-adres een heel ander
  // apparaat kunnen schakelen, of het wachtwoord bij een ander terechtkomen.
  if (!j.host.verifiedAt) {
    Host now = j.host;
    r.err = identify(now);
    if (r.err == Err::Offline) r.err = identify(now);      // net wakker: het eerste pakketje gaat wel eens verloren
    if (r.err == Err::Ok && strcmp(now.mac, j.host.mac)) r.err = Err::Other;
    if (r.err != Err::Ok) return r;
  }
  r.verified = true;
  if (j.what == What::Ble) {
    r.err = bleInstall(j.host, j.text);
    r.host.ble = r.err == Err::Ok && !j.text.empty();
    return r;
  }
  if (j.what == What::Net) {
    r.err = netInstall(r.host, j.text, j.action);
    return r;
  }
  r.err = j.what == What::Status ? status(j, r.state) : command(j, r.state);
  return r;
}

// ── wachtrijen tussen de hoofdtaak en de netwerktaken ──
namespace {
struct Queue {
  std::mutex m;
  std::condition_variable cv;
  std::deque<Job> jobs;
};
}
static Queue commandQueue, statusQueue;
static std::mutex resultLock;
static std::deque<Result> results;

static void push(Queue &q, const Job &j) {
  {
    std::lock_guard<std::mutex> l(q.m);
    q.jobs.push_back(j);
  }
  q.cv.notify_one();
}

static void done(Result &&r);
static void run(void *arg) {
  Queue &q = *(Queue *)arg;
  while (true) {
    Job j;
    {
      std::unique_lock<std::mutex> l(q.m);
      q.cv.wait(l, [&] { return !q.jobs.empty(); });
      j = q.jobs.front();
      q.jobs.pop_front();
    }
    done(work(j));
  }
}

static void done(Result &&r) {
  std::lock_guard<std::mutex> l(resultLock);
  results.push_back(std::move(r));
}

// Zoeken duurt een paar seconden; daarom even een eigen taak, dan gaan de standen gewoon door.
static void searchOnce(void *) {
  Job j = {};
  j.what = What::Find;
  done(work(j));
#ifdef ESP_PLATFORM
  vTaskDelete(nullptr);
#endif
}

static bool started = false;
void shellyBegin() {
  if (started) return;
  started = true;
#ifdef ESP_PLATFORM
  xTaskCreate(run, "shelly_cmd", 8192, &commandQueue, 2, nullptr);
  xTaskCreate(run, "shelly_get", 8192, &statusQueue, 1, nullptr);
#else
  std::thread(run, &commandQueue).detach();
  std::thread(run, &statusQueue).detach();
#endif
  // Lampen die de vorige keer weg waren als laatste, zodat ze de rest niet ophouden.
  for (uint8_t i = 0; i < deviceCount; i++) devices[i].pollAt = millis() + (devices[i].known ? 0 : 500);
}

// ── hoofdtaak ──
static bool searching = false, probing = false;
static Err probeErr = Err::Ok;
static std::vector<Channel> probeChannels;
static std::vector<Found> found;
static Host probeHost = {};
static bool probeDone = false, findDone = false;
static uint32_t lastFind = 0;

static Host *mainHost() {
  for (uint8_t i = 0; i < hostCount; i++) if (hosts[i].main) return &hosts[i];
  return nullptr;
}

// Adres van deze Shelly op het netwerk waar we nu op zitten; leeg = hier niet te bereiken.
static const char *address(const Host &h) {
  if (!wlanConnected()) return "";
  if (wlanHome()) return h.ip;
  if (h.apSsid[0] && wlanNet() == h.apSsid) return SHELLY_NET "1";
  Host *m = mainHost();
  return m && wlanNet() == m->apSsid ? h.netIp : "";
}

static bool makeJob(Job &j, What what, const char *id) {
  j = {};
  j.what = what;
  Host *h = hostByMac(id + 7);
  if (!h || !parseId(id, j.lamp)) return false;
  j.host = *h;
  strlcpy(j.host.ip, address(*h), sizeof(j.host.ip));
  if (!j.host.ip[0]) return false;
  if (h->verifiedAt && millis() - h->verifiedAt > VERIFY_MS) j.host.verifiedAt = 0;
  strlcpy(j.id, id, sizeof(j.id));
  return true;
}

Path shellyPath(const char *id, uint8_t route) {
  Host *h = hostByMac(id + 7);
  if (!h || !options.shelly) return Path::None;
  bool ble = options.ble && h->ble;
  if (route == ROUTE_BLE) return ble ? Path::Ble : Path::None;
  if (address(*h)[0]) return Path::Wifi;
  // Pas Bluetooth als duidelijk is dat de thuiswifi er niet is.
  return route == ROUTE_AUTO && ble && wlanHomeMissing() ? Path::Ble : Path::None;
}

bool shellyMainNet(char *ssid, char *pass) {
  Host *m = mainHost();
  if (!m || !m->apSsid[0] || !netPass.length()) return false;
  strlcpy(ssid, m->apSsid, 33);
  strlcpy(pass, netPass.c_str(), 65);
  return true;
}
bool shellyNeedsNet(const char *id, uint8_t route, char *ssid, char *pass) {
  Host *h = hostByMac(id + 7);
  if (!h || route == ROUTE_BLE || (route == ROUTE_AUTO && options.ble && h->ble)) return false;
  if (h->gen == 1) return shellyMainNet(ssid, pass);
  if (!h->apSsid[0] || !netPass.length()) return false;
  strlcpy(ssid, h->apSsid, 33);
  strlcpy(pass, netPass.c_str(), 65);
  return true;
}

static uint16_t blePending = 0;
static bool viaBle(uint16_t cmdId, const char *id, const char *action, int32_t value) {
  Lamp lamp;
  if (!parseId(id, lamp)) return false;
  BleAct a = !strcmp(action, "turn_on") ? BleAct::On : !strcmp(action, "turn_off") ? BleAct::Off : !strcmp(action, "toggle") ? BleAct::Toggle
           : !strcmp(action, "brightness") ? BleAct::Bright : !strcmp(action, "timer_off_in") ? BleAct::TimerMinutes : BleAct::TimerStop;
  if (a == BleAct::TimerMinutes) value = max<int32_t>(1, (value + 30) / 60);
  if (!bleSend(id + 7, lamp.light, lamp.ch, a, value)) return false;
  blePending = cmdId;
  return true;
}

bool shellySend(uint16_t cmdId, const char *id, Path path, const char *action, int32_t value, uint32_t timerAt) {
  if (path == Path::Ble) return viaBle(cmdId, id, action, value);
  Job j;
  if (!started || !makeJob(j, What::Command, id)) return false;
  j.cmdId = cmdId;
  j.action = action;
  j.value = value;
  uint32_t now = clockEpoch();
  if (now && timerAt > now) j.timerLeft = timerAt - now;
  push(commandQueue, j);
  return true;
}

// Taken van de webpagina, één voor één.
namespace { struct Step { String mac; Err err; bool done; }; }
static std::vector<Step> steps;
static What stepsFor = What::Ble;
static bool stepBusy = false, bleOn = false;

static void nextStep() {
  if (stepBusy) return;
  for (Step &s : steps) {
    if (s.done) continue;
    Host *h = hostByMac(s.mac.c_str());
    if (!h || !wlanHome()) {
      s.done = true;
      s.err = Err::Offline;
      continue;
    }
    Job j = {};
    j.what = stepsFor;
    j.host = *h;
    memcpy(j.id + 7, h->mac, sizeof(h->mac));
    if (stepsFor == What::Ble && bleOn) j.text = bleScript();
    if (stepsFor == What::Net) {
      Host *m = mainHost();
      j.text = m ? m->apSsid : "";
      j.action = netPass.c_str();
    }
    stepBusy = true;
    push(commandQueue, j);
    return;
  }
}

bool shellySetBle(const char *mac, bool on) {
  Host *h = strlen(mac) == 12 ? hostByMac(mac) : nullptr;
  if (stepBusy || !started || !h || h->gen == 1) return false;
  stepsFor = What::Ble;
  bleOn = on;
  steps = {{h->mac, Err::Ok, false}};
  nextStep();
  return true;
}

bool shellyPrepareNet(const char *mainMac) {
  Host *m = strlen(mainMac) == 12 ? hostByMac(mainMac) : nullptr;
  if (stepBusy || !started || !wlanHome() || !m || m->gen == 1) return false;
  if (netPass.length() != 16) {
    static const char ABC[] = "abcdefghjkmnpqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    netPass = "";
    for (int i = 0; i < 16; i++) netPass += ABC[esp_random() % (sizeof(ABC) - 1)];
  }
  steps.clear();
  steps.push_back({m->mac, Err::Ok, false});            // de hoofd-Shelly eerst: de rest heeft zijn netwerknaam nodig
  for (uint8_t i = 0; i < hostCount; i++) {
    hosts[i].main = &hosts[i] == m;
    if (&hosts[i] != m) steps.push_back({hosts[i].mac, Err::Ok, false});
  }
  save();
  stepsFor = What::Net;
  nextStep();
  return true;
}

void shellyFind() {
  if (searching || !started || !wlanHome()) return;
  searching = true;
  lastFind = max<uint32_t>(1, millis());
#ifdef ESP_PLATFORM
  if (xTaskCreate(searchOnce, "shelly_find", 6144, nullptr, 1, nullptr) != pdPASS) searching = false;
#else
  std::thread(searchOnce, nullptr).detach();
#endif
}

bool shellyProbe(const char *ip, const char *pass) {
  unsigned a, b, c, d;
  char rest;
  if (probing || !started || !wlanHome() || strlen(pass) >= sizeof(Host::pass)) return false;
  if (sscanf(ip, "%u.%u.%u.%u%c", &a, &b, &c, &d, &rest) != 4 || !a || a > 223 || b > 255 || c > 255 || d > 255) return false;
  Job j = {};
  j.what = What::Probe;
  snprintf(j.host.ip, sizeof(j.host.ip), "%u.%u.%u.%u", a, b, c, d);
  strlcpy(j.host.pass, pass, sizeof(j.host.pass));
  probing = true;
  probeDone = false;
  push(commandQueue, j);
  return true;
}

static const char *errText(Err e) {
  switch (e) {
    case Err::Offline: return "Reageert niet";
    case Err::Auth:    return "Wachtwoord klopt niet";
    case Err::Https:   return "Alleen HTTPS";
    case Err::Other:   return "Andere Shelly op dit IP";
    case Err::LampOff: return "Lamp is al uit";
    default:           return "Dat is niet gelukt";
  }
}

static void apply(DeviceInfo &d, const State &s) {
  uint32_t now = clockEpoch();
  devicesReport(d, true, s.on, s.bright >= 0, s.bright > 0 ? s.bright : 0, s.timer && now ? now + s.timer : 0);
}

static void handle(Result &r) {
  if (r.what == What::Find) {
    searching = false;
    findDone = true;
    found.swap(r.found);
    // Heeft een bekende Shelly een ander adres gekregen, dan nemen we dat over.
    bool changed = false;
    for (Found &f : found)
      for (uint8_t i = 0; i < hostCount; i++) {
        size_t n = f.tail.length();
        if (n < 6 || n > 12 || strcmp(hosts[i].mac + 12 - n, f.tail.c_str()) || f.ip == hosts[i].ip) continue;
        strlcpy(hosts[i].ip, f.ip.c_str(), sizeof(hosts[i].ip));
        hosts[i].verifiedAt = 0;
        changed = true;
      }
    if (!changed) return;
    save();
    for (uint8_t i = 0; i < deviceCount; i++) devices[i].pollAt = millis();
    return;
  }
  if (r.what == What::Probe) {
    probing = false;
    probeDone = true;
    probeErr = r.err;
    probeHost = r.host;
    memset(probeHost.pass, 0, sizeof(probeHost.pass));
    probeChannels.swap(r.channels);
    if (r.err != Err::Ok || probeChannels.empty()) return;
    Host *h = hostByMac(r.host.mac);
    if (!h) {
      if (hostCount >= MAX_HOSTS) shellyPrune();
      if (hostCount >= MAX_HOSTS) {
        probeErr = Err::Refused;
        return;
      }
      h = &hosts[hostCount++];
      *h = {};
    }
    r.host.ble = h->ble && !strcmp(h->mac, r.host.mac);       // wat al was ingesteld, blijft
    r.host.main = h->main && !strcmp(h->mac, r.host.mac);
    if (!strcmp(h->mac, r.host.mac)) {
      memcpy(r.host.apSsid, h->apSsid, sizeof(h->apSsid));
      memcpy(r.host.netIp, h->netIp, sizeof(h->netIp));
    }
    *h = r.host;
    h->verifiedAt = max<uint32_t>(1, millis());
    save();
    for (uint8_t i = 0; i < deviceCount; i++) devices[i].pollAt = millis();
    return;
  }

  if (r.what == What::Sweep) {
    searching = false;
    bool changed = false;
    for (Found &f : r.found)
      if (Host *h = hostByMac(f.tail.c_str())) {
        changed |= strcmp(h->netIp, f.ip.c_str()) != 0;
        strlcpy(h->netIp, f.ip.c_str(), sizeof(h->netIp));
      }
    if (changed) save();
    for (uint8_t i = 0; i < deviceCount; i++) devices[i].pollAt = millis();
    return;
  }
  if (r.what == What::Ble || r.what == What::Net) {
    stepBusy = false;
    for (Step &s : steps)
      if (!strcmp(s.mac.c_str(), r.host.mac)) {
        s.done = true;
        s.err = r.err;
      }
    if (Host *h = hostByMac(r.host.mac)) {
      if (r.what == What::Ble && (r.err == Err::Ok || !bleOn)) h->ble = r.host.ble;
      if (r.what == What::Net && r.err == Err::Ok) memcpy(h->apSsid, r.host.apSsid, sizeof(h->apSsid));
      save();
    }
    nextStep();
    return;
  }

  Host *h = hostByMac(r.id + 7);
  if (h && strcmp(address(*h), r.host.ip)) h = nullptr;          // antwoord van het vorige adres
  if (h && r.verified && !h->verifiedAt) h->verifiedAt = max<uint32_t>(1, millis());
  if (h && (r.err == Err::Offline || r.err == Err::Other || r.err == Err::Https)) h->verifiedAt = 0;

  int dev = -1;
  for (uint8_t i = 0; i < deviceCount; i++) if (!strcmp(devices[i].entityId, r.id)) dev = i;
  if (r.what == What::Command) {
    actDone(r.cmdId, r.err == Err::Ok, r.err == Err::Ok ? "" : errText(r.err));
    if (dev < 0) return;
    if (r.err == Err::Ok && r.state.valid) apply(devices[dev], r.state);
    devices[dev].pollAt = millis() + (r.err == Err::Ok ? 700 : 0);
    return;
  }
  if (dev < 0) return;
  DeviceInfo &d = devices[dev];
  d.polling = false;
  if (r.err == Err::Ok) {
    d.misses = 0;
    d.pollAt = millis() + POLL_MS;
    if (!actPending(dev)) apply(d, r.state);
    return;
  }
  // Eén gemist antwoord is niets; pas bij de tweede tonen we "weg".
  if (d.misses < 255) d.misses++;
  d.pollAt = millis() + (d.misses < 2 ? 300 : POLL_MISSING_MS);
  if (d.misses < 2) return;
  d.known = false;
  d.fresh = true;
  if ((r.err == Err::Offline || r.err == Err::Other) && (!lastFind || millis() - lastFind > REFIND_MS)) shellyFind();
}

// Op het netwerk van de hoofd-Shelly: uitzoeken welk adres elke dimmer daar heeft.
static void sweepNet() {
  static uint32_t last = 0;
  static String net;
  if (wlanHome() || !wlanConnected()) {
    net = "";
    return;
  }
  Host *m = mainHost();
  if (net != wlanNet()) {                                // ander netwerk: adressen opnieuw controleren
    net = wlanNet();
    last = 0;
    for (uint8_t i = 0; i < hostCount; i++) hosts[i].verifiedAt = 0;
    for (uint8_t i = 0; i < deviceCount; i++) {
      devices[i].pollAt = millis();
      devices[i].misses = 0;
    }
  }
  if (!m || net != m->apSsid || searching) return;
  bool missing = false;
  for (uint8_t i = 0; i < deviceCount; i++) {
    if (!devicesIsShelly(devices[i].entityId)) continue;
    Host *h = hostByMac(devices[i].entityId + 7);
    missing |= h && h->gen == 1 && (!h->netIp[0] || devices[i].misses >= 2);
  }
  if (!missing || (last && millis() - last < 15000)) return;
  last = max<uint32_t>(1, millis());
  searching = true;
  Job j = {};
  j.what = What::Sweep;
  push(statusQueue, j);
}

void shellyLoop() {
  while (true) {
    Result r;
    {
      std::lock_guard<std::mutex> l(resultLock);
      if (results.empty()) break;
      r = std::move(results.front());
      results.pop_front();
    }
    handle(r);
  }
  bleLoop();
  if (blePending && !bleBusy()) {
    uint16_t id = blePending;
    blePending = 0;
    actDone(id, true, "");
  }
  sweepNet();
  if (!started || !wlanConnected() || !options.shelly) return;
  uint32_t now = millis();
  for (uint8_t i = 0; i < deviceCount; i++) {
    DeviceInfo &d = devices[i];
    Job j;
    if (d.polling || (int32_t)(now - d.pollAt) < 0 || !devicesIsShelly(d.entityId)) continue;
    if (!makeJob(j, What::Status, d.entityId)) {          // op dit netwerk niet te bereiken
      if (wlanHome()) d.known = false;
      d.fresh = wlanHome();
      d.pollAt = now + POLL_MISSING_MS;
      continue;
    }
    d.polling = true;
    push(statusQueue, j);
  }
}

String shellyJson() {
  JsonDocument doc;
  doc["wifi"] = wlanHome();
  doc["searching"] = searching;
  doc["searched"] = findDone;
  doc["probing"] = probing;
  JsonArray list = doc["found"].to<JsonArray>();
  for (Found &f : found) {
    JsonObject o = list.add<JsonObject>();
    o["ip"] = f.ip;
    o["name"] = f.name;
  }
  if (probeDone) {
    JsonObject p = doc["probe"].to<JsonObject>();
    p["ip"] = probeHost.ip;
    p["model"] = probeHost.model;
    p["error"] = probeErr == Err::Ok ? "" : errText(probeErr);
    p["auth"] = probeErr == Err::Auth;
    p["https"] = probeErr == Err::Https;
    JsonArray ch = p["channels"].to<JsonArray>();
    if (probeErr == Err::Ok)
      for (Channel &c : probeChannels) {
        JsonObject o = ch.add<JsonObject>();
        o["id"] = c.id;
        o["name"] = c.name;
      }
  }
  JsonObject known = doc["hosts"].to<JsonObject>();       // zonder wachtwoorden
  for (uint8_t i = 0; i < hostCount; i++) {
    JsonObject o = known[hosts[i].mac].to<JsonObject>();
    o["ip"] = hosts[i].ip;
    o["model"] = hosts[i].model;
    o["gen"] = hosts[i].gen;
    o["ble"] = hosts[i].ble;
    o["main"] = hosts[i].main;
    o["net"] = hosts[i].gen == 1 ? "" : hosts[i].apSsid;
  }
  doc["working"] = stepBusy;
  JsonObject did = doc["steps"].to<JsonObject>();
  for (Step &s : steps) did[s.mac] = !s.done ? "bezig" : s.err == Err::Ok ? "klaar" : errText(s.err);
  String out;
  serializeJson(doc, out);
  return out;
}
