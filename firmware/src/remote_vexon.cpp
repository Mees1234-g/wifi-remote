#include "remote_vexon.h"
#include "remote_actions.h"
#include "remote_devices.h"
#include "remote_http.h"
#include "remote_options.h"
#include "remote_settings.h"
#include "remote_shelly.h"
#include "remote_wlan.h"
#include <ArduinoJson.h>
#include <Preferences.h>
#include <SHA2Builder.h>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <vector>
#ifdef ESP_PLATFORM
#include <mdns.h>
#else
#include <thread>
#endif

static const uint32_t POLL_MS = 4000;
static const uint32_t POLL_DOWN_MS = 15000;

namespace {                                      // eigen soorten: remote_shelly.cpp heeft dezelfde namen
enum class What : uint8_t { Poll, Command, Certificate, Pair };
enum class Err : uint8_t { Ok, Offline, Untrusted, Token, Refused, Missing };

struct Link { std::string host, ca, token; };
struct Job { What what; Link link; uint16_t cmdId; std::string dev; uint8_t out; const char *action; int32_t value; bool wasOn; std::string code; };
struct Output { std::string id, name; uint8_t out; bool on, dim, online; int bright; };
struct Result { What what; Err err; uint16_t cmdId; std::vector<Output> outputs; std::string text; };
}

static Link mine;
static Preferences vp;
static bool started = false, polling = false, listWanted = false;
static Err state = Err::Ok;
static bool answered = false;
static uint32_t pollAt = 0;
static std::vector<Output> outputs;
static Link candidate;                      // nog niet gekoppeld: adres en certificaat
static bool working = false;
static std::string problem;

void vexonLoad() {
  if (!vp.begin("vexon", true)) return;
  mine.host = vp.getString("host", "").c_str();
  mine.token = vp.getString("token", "").c_str();
  size_t n = vp.getBytesLength("ca");
  mine.ca.resize(n);
  if (n) vp.getBytes("ca", &mine.ca[0], n);
  vp.end();
}
static void save() {
  vp.begin("vexon", false);
  vp.clear();
  if (!mine.token.empty()) {
    vp.putString("host", mine.host.c_str());
    vp.putString("token", mine.token.c_str());
    vp.putBytes("ca", mine.ca.data(), mine.ca.size());
  }
  vp.end();
}
void vexonClear() {
  mine = Link();
  save();
  answered = false;
  state = Err::Ok;
}
bool vexonPaired() { return !mine.token.empty(); }
bool vexonOnline() { return answered && state == Err::Ok; }
bool vexonDown() { return !vexonPaired() || (answered && state != Err::Ok); }

// ── netwerktaak ──────────────────────────────────────────
static std::string resolve(const std::string &host) {
  if (host.size() < 7 || host.compare(host.size() - 6, 6, ".local")) return host;
#ifdef ESP_PLATFORM
  static std::string name, ip;                   // alleen deze taak komt hieraan
  if (name == host) return ip;
  esp_ip4_addr_t a = {};
  if (mdns_query_a(host.substr(0, host.size() - 6).c_str(), 2000, &a) != ESP_OK) return "";
  name = host;
  ip = IPAddress(a.addr).toString().c_str();
  return ip;
#else
  return "127.0.0.21";
#endif
}

static bool fromBase64(const std::string &in, std::string &out) {
  uint32_t v = 0;
  int bits = 0;
  for (char c : in) {
    int d = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
    if (c == '\n' || c == '\r' || c == '=') continue;
    if (d < 0) return false;
    v = v << 6 | d;
    if ((bits += 6) >= 8) out += (char)(v >> (bits -= 8));
  }
  return !out.empty();
}

static HttpsLink https;                          // alleen de netwerktaak
static Err ask(const Link &l, const char *path, const std::string *post, std::string &body) {
  std::string ip = resolve(l.host);
  if (ip.empty()) return Err::Offline;
  std::string head = "User-Agent: Wifi-afstandsbediening\r\nX-VEXON: 1\r\n";
  if (!l.token.empty()) head += "Authorization: Bearer " + l.token + "\r\n";
  HttpReply r = https.request(ip.c_str(), l.ca, path, head, post);
  body.swap(r.body);
  if (!r.code) return https.untrusted ? Err::Untrusted : Err::Offline;
  if (r.code == 401) return Err::Token;
  if (r.code == 404) return Err::Missing;
  return r.code == 200 ? Err::Ok : Err::Refused;
}

static Err poll(const Link &l, std::vector<Output> &out) {
  std::string body;
  Err e = ask(l, "/api/apparaten", nullptr, body);
  if (e != Err::Ok) return e;
  JsonDocument filter, doc;
  JsonObject f = filter.add<JsonObject>();
  f["id"] = f["naam"] = f["online"] = f["uitgang_namen"] = true;
  f["uitgangen"][0]["aan"] = f["uitgangen"][0]["helderheid"] = true;
  if (deserializeJson(doc, body, DeserializationOption::Filter(filter)) || !doc.is<JsonArray>()) return Err::Refused;
  for (JsonObject a : doc.as<JsonArray>()) {
    uint8_t k = 0;
    size_t n = a["uitgangen"].size();
    for (JsonObject u : a["uitgangen"].as<JsonArray>()) {
      Output o;
      o.id = a["id"] | "";
      o.name = a["naam"] | "";
      const char *own = a["uitgang_namen"][k] | "";
      if (*own) o.name = own;
      else if (n > 1) o.name += " " + std::to_string(k + 1);
      o.out = k++;
      o.on = u["aan"] | false;
      o.dim = u["helderheid"].is<float>();
      o.bright = u["helderheid"] | 0.0f;
      o.online = a["online"] | false;
      out.push_back(o);
    }
  }
  return Err::Ok;
}

static Err set(const Job &j, const char *json) {
  std::string body = json, path = "/api/apparaten/" + j.dev + "/uitgang/" + std::to_string(j.out) + "/zet";
  std::string answer;
  Err e = ask(j.link, path.c_str(), &body, answer);
  if (e != Err::Ok) return e;
  JsonDocument filter, doc;
  filter["ok"] = true;
  if (!deserializeJson(doc, answer, DeserializationOption::Filter(filter)) && doc["ok"].is<bool>() && !doc["ok"].as<bool>()) return Err::Refused;
  return Err::Ok;
}

static Err command(const Job &j) {
  if (!strcmp(j.action, "turn_on")) return set(j, "{\"aan\":true}");
  if (!strcmp(j.action, "turn_off")) return set(j, "{\"aan\":false}");
  if (!strcmp(j.action, "brightness")) {
    if (!j.wasOn) {
      Err e = set(j, "{\"aan\":true}");
      if (e != Err::Ok) return e;
    }
    return set(j, ("{\"helderheid\":" + std::to_string(j.value) + "}").c_str());
  }
  // Omzetten: eerst de echte stand ophalen.
  std::vector<Output> now;
  Err e = poll(j.link, now);
  if (e != Err::Ok) return e;
  for (Output &o : now)
    if (o.id == j.dev && o.out == j.out) return set(j, o.on ? "{\"aan\":false}" : "{\"aan\":true}");
  return Err::Missing;
}

static Err certificate(Job &j, std::string &text) {
  std::string ip = resolve(j.link.host);
  if (ip.empty()) return Err::Offline;
  HttpReply r = httpGet(ip.c_str(), "/vexon-ca.crt");
  if (!r.code) return Err::Offline;
  if (r.code != 200) return Err::Refused;
  size_t a = r.body.find("-----BEGIN CERTIFICATE-----"), b = r.body.find("-----END CERTIFICATE-----");
  if (a != std::string::npos && b != std::string::npos) {
    if (!fromBase64(r.body.substr(a + 27, b - a - 27), text)) return Err::Refused;
  } else text = r.body;
  return text.size() > 100 && text.size() < 4000 && text[0] == 0x30 ? Err::Ok : Err::Refused;
}

static Err pairing(Job &j, std::string &text) {
  JsonDocument q, a;
  q["code"] = j.code;
  q["soort"] = "app";
  std::string body, answer;
  serializeJson(q, body);
  Err e = ask(j.link, "/api/scherm/koppel", &body, answer);
  deserializeJson(a, answer);
  text = a["fout"] | "";
  if (e != Err::Ok) return e;
  text = a["token"] | "";
  return text.empty() ? Err::Refused : Err::Ok;
}

static Result work(Job &j) {
  Result r = {};
  r.what = j.what;
  r.cmdId = j.cmdId;
  switch (j.what) {
    case What::Poll: r.err = poll(j.link, r.outputs); break;
    case What::Command: r.err = command(j); break;
    case What::Certificate: r.err = certificate(j, r.text); break;
    case What::Pair: r.err = pairing(j, r.text); break;
  }
  return r;
}

static std::mutex jobLock, resultLock;
static std::condition_variable jobReady;
static std::deque<Job> jobs;
static std::deque<Result> results;

static void push(Job &&j) {
  {
    std::lock_guard<std::mutex> l(jobLock);
    // Een opdracht gaat voor het ophalen van standen.
    if (j.what == What::Command) jobs.push_front(std::move(j));
    else jobs.push_back(std::move(j));
  }
  jobReady.notify_one();
}
static void run(void *) {
  while (true) {
    Job j;
    {
      std::unique_lock<std::mutex> l(jobLock);
      jobReady.wait(l, [] { return !jobs.empty(); });
      j = std::move(jobs.front());
      jobs.pop_front();
    }
    Result r = work(j);
    std::lock_guard<std::mutex> l(resultLock);
    results.push_back(std::move(r));
  }
}

void vexonBegin() {
  if (started || !options.vexon) return;
  started = true;
#ifdef ESP_PLATFORM
  xTaskCreate(run, "vexon", 10240, nullptr, 2, nullptr);
#else
  std::thread(run, nullptr).detach();
#endif
}

// ── hoofdtaak ────────────────────────────────────────────
static const char *errText(Err e) {
  switch (e) {
    case Err::Offline:   return "VEXON reageert niet";
    case Err::Untrusted: return "Vreemd certificaat";
    case Err::Token:     return "Koppel VEXON opnieuw";
    case Err::Missing:   return "Staat niet in VEXON";
    default:             return "Dat is niet gelukt";
  }
}

static bool ready() { return started && wlanHome(); }

bool vexonSend(uint16_t cmdId, uint8_t dev, const char *action, int32_t value) {
  if (!ready() || !vexonPaired()) return false;
  std::string id = devices[dev].entityId + 6;
  size_t slash = id.rfind('/');
  Job j = {};
  j.what = What::Command;
  j.link = mine;
  j.cmdId = cmdId;
  j.dev = id.substr(0, slash);
  j.out = atoi(id.c_str() + slash + 1);
  j.action = action;
  j.value = value;
  j.wasOn = devices[dev].on;
  push(std::move(j));
  return true;
}

bool vexonFind(const char *host) {
  size_t n = strlen(host);
  if (working || !ready() || !n || n > 60 || strspn(host, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-") != n) return false;
  candidate = Link();
  candidate.host = host;
  Job j = {};
  j.what = What::Certificate;
  j.link = candidate;
  working = true;
  problem = "";
  push(std::move(j));
  return true;
}
bool vexonPair(const char *code) {
  if (working || !ready() || candidate.ca.empty() || strlen(code) > 20) return false;
  Job j = {};
  j.what = What::Pair;
  j.link = candidate;
  for (const char *p = code; *p; p++) if (*p != ' ' && *p != '-') j.code += *p;
  working = true;
  problem = "";
  push(std::move(j));
  return true;
}
void vexonList() {
  listWanted = true;
  pollAt = millis();
}

static void handle(Result &r) {
  if (r.what == What::Certificate || r.what == What::Pair) {
    working = false;
    if (r.err != Err::Ok) {
      problem = r.what == What::Certificate ? (r.err == Err::Offline ? "Geen VEXON gevonden op dit adres." : "Op dit adres staat geen VEXON-certificaat.")
              : !r.text.empty() ? r.text : r.err == Err::Token || r.err == Err::Refused ? "De code klopt niet of is verlopen." : errText(r.err);
      return;
    }
    if (r.what == What::Certificate) {
      candidate.ca = r.text;
      return;
    }
    candidate.token = r.text;
    mine = candidate;
    candidate = Link();
    save();
    vexonList();
    return;
  }
  bool ok = r.err == Err::Ok || (r.what == What::Command && (r.err == Err::Refused || r.err == Err::Missing));
  state = ok ? Err::Ok : r.err;
  answered = true;
  if (r.what == What::Command) {
    actDone(r.cmdId, r.err == Err::Ok, r.err == Err::Ok ? "" : errText(r.err), r.err == Err::Offline);
    pollAt = millis() + 500;
    return;
  }
  polling = false;
  pollAt = millis() + (ok ? POLL_MS : POLL_DOWN_MS);
  for (uint8_t i = 0; i < deviceCount; i++) {
    DeviceInfo &d = devices[i];
    if (devicesKind(d.entityId) != Kind::Vexon) continue;
    bool found = false;
    for (Output &o : r.outputs) {
      if (("vexon/" + o.id + "/" + std::to_string(o.out)) != d.entityId) continue;
      found = true;
      if (!actPending(i)) devicesReport(d, o.online, o.on, o.dim, o.bright, o.on ? d.timerAt : 0);
    }
    // VEXON weg maar de Shelly zelf bekend: dan blijft de lamp gewoon te bedienen.
    if (!found && !(r.err != Err::Ok && actDirect(i))) {
      d.known = false;
      d.fresh = true;
    }
  }
  if (r.err == Err::Ok && listWanted) {
    listWanted = false;
    outputs.swap(r.outputs);
  }
}

void vexonLoop() {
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
  if (polling || !ready() || !vexonPaired() || (int32_t)(millis() - pollAt) < 0) return;
  Job j = {};
  j.what = What::Poll;
  j.link = mine;
  polling = true;
  push(std::move(j));
}

String vexonJson() {
  JsonDocument doc;
  doc["paired"] = vexonPaired();
  doc["host"] = mine.host;
  doc["online"] = vexonOnline();
  doc["busy"] = working || listWanted;
  doc["error"] = !problem.empty() ? problem : vexonPaired() && answered && state != Err::Ok ? std::string(errText(state)) : std::string();
  if (!candidate.ca.empty()) {
    SHA256Builder b;
    b.begin();
    b.add((const uint8_t *)candidate.ca.data(), candidate.ca.size());
    b.calculate();
    std::string hex = b.toString().c_str(), shown;
    for (size_t i = 0; i < hex.size(); i++) {
      if (i && i % 2 == 0) shown += ':';
      shown += (char)toupper(hex[i]);
    }
    doc["fingerprint"] = shown;
  }
  JsonArray list = doc["outputs"].to<JsonArray>();
  for (Output &o : outputs) {
    std::string id = "vexon/" + o.id + "/" + std::to_string(o.out);
    if (devicesKind(id.c_str()) != Kind::Vexon) continue;
    JsonObject e = list.add<JsonObject>();
    e["id"] = id;
    e["name"] = o.name;
    e["dim"] = o.dim;
  }
  String out;
  serializeJson(doc, out);
  return out;
}
