// Draait de echte Shelly-, opdracht- en lampencode tegen nagemaakte Shelly's (shelly_nep.py).
#include <Arduino.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <chrono>
#include <ctime>
#include <thread>
#include <vector>
#include "remote_actions.h"
#include "remote_ble.h"
#include "remote_clock.h"
#include "remote_devices.h"
#include "remote_http.h"
#include "remote_options.h"
#include "remote_shelly.h"
#include "remote_vexon.h"

uint32_t fakeMillis = 0;                 // hier loopt de echte tijd
static bool ha = false, wifi = true, clockOk = true;
static std::string toast;
static std::vector<std::string> mqtt;
static std::vector<std::pair<std::string, std::string>> onNetwork;
static int checks = 0, fails = 0;

static uint32_t real() {
  using namespace std::chrono;
  static auto t0 = steady_clock::now();
  return 1000 + duration_cast<milliseconds>(steady_clock::now() - t0).count();
}
bool haConnected() { return ha; }
bool haPublish(const char *, const char *p) { mqtt.push_back(p); return true; }
static std::string net;                  // leeg = thuiswifi
static bool missing = false, hub = false;
static int pressed = 0;
static std::vector<std::string> air;     // uitgezonden Bluetooth-berichten (hex)
bool wlanConnected() { return wifi; }
bool wlanHome() { return wifi && net.empty(); }
bool wlanHomeMissing() { return missing; }
String wlanNet() { return wifi ? net : ""; }
bool matterPress(uint8_t b) { if (hub) pressed = b; return hub; }
void fakeAdvertise(const uint8_t *d, size_t n) {
  std::string h;
  char b[3];
  for (size_t i = 0; i < n; i++) { snprintf(b, sizeof(b), "%02x", d[i]); h += b; }
  air.push_back(h);
}
uint32_t clockEpoch() { return clockOk ? time(nullptr) : 0; }
int clockMinutes() { return 600; }
uint32_t clockNext(uint16_t) { return clockOk ? time(nullptr) + 5400 : 0; }
void uiToast(const char *t) { toast = t; }
void uiHintMore() {}
uint32_t esp_random() { return rand(); }
void fakeFind(std::vector<std::pair<std::string, std::string>> &o) { o = onNetwork; }

static void check(bool ok, const char *what) {
  checks++;
  if (!ok) { fails++; printf("FOUT: %s (melding: %s)\n", what, toast.c_str()); }
}
template <class F> static bool until(F f, uint32_t ms = 6000) {
  uint32_t t = real();
  while (real() - t < ms) {
    fakeMillis = real();
    shellyLoop();
    vexonLoop();
    actLoop();
    if (f()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(3));
  }
  return false;
}
static void wait(uint32_t ms) { until([] { return false; }, ms); }
static bool idle() { return until([] { return !actBusy(); }, 12000); }
static std::string log(int n) {
  char ip[20];
  snprintf(ip, sizeof(ip), "127.0.0.%d", n);
  return httpGet(ip, "/log").body;
}
static bool has(const std::string &s, const char *p) { return s.find(p) != std::string::npos; }
static JsonDocument probe(const char *ip, const char *pass) {
  JsonDocument d;
  if (!shellyProbe(ip, pass)) return d;
  until([&] { deserializeJson(d, shellyJson()); return !d["probing"].as<bool>(); }, 9000);
  return d;
}

int main(int argc, char **argv) {
  optionsLoad();
  check(optionsApply(R"({"vexon":true})"), "VEXON aan");
  shellyLoad();
  shellyBegin();
  vexonLoad();
  vexonBegin();

  // uitlezen
  check(!shellyProbe("onzin", "") && !shellyProbe("1.2.3.400", "") && !shellyProbe("1.2.3.4/x", ""), "onzinadres geweigerd");
  JsonDocument d = probe("127.0.0.11", "");
  check(d["probe"]["model"] == "Dimmer 2" && d["probe"]["channels"][0]["name"] == "Eettafel", "Dimmer 2 herkend");
  check(d["probe"]["channels"][0]["id"] == "shelly/a4cf12f45b2c/light0", "naam van de uitgang");
  check(probe("127.0.0.12", "")["probe"]["auth"] == true, "Gen1 vraagt wachtwoord");
  check(probe("127.0.0.12", "fout")["probe"]["auth"] == true, "Gen1 verkeerd wachtwoord");
  check(probe("127.0.0.12", "gehéim #1")["probe"]["channels"].size() == 1, "Gen1 goed wachtwoord");
  check(probe("127.0.0.13", "")["probe"]["auth"] == true, "Gen2 vraagt wachtwoord");
  check(probe("127.0.0.13", "fout")["probe"]["auth"] == true, "Gen2 verkeerd wachtwoord");
  d = probe("127.0.0.13", "Zeer:Geheim");
  check(d["probe"]["channels"].size() == 3 && d["probe"]["channels"][0]["name"] == "Tuin" &&
        d["probe"]["channels"][2]["name"] == "Meterkast 3", "Pro 3: drie uitgangen met namen");
  check(!has(shellyJson(), "Geheim") && !has(shellyJson(), "geh"), "wachtwoorden komen nooit terug");
  check(probe("127.0.0.14", "")["probe"]["channels"][0]["id"] == "shelly/80646fddee01/light0", "Plus 0-10V dimbaar");
  check(probe("127.0.0.15", "")["probe"]["https"] == true, "alleen-HTTPS herkend");
  check(probe("127.0.0.99", "")["probe"]["error"] == "Reageert niet", "leeg adres");
  probe("127.0.0.16", "");

  // lijst: Shelly's naast Home Assistant
  check(!devicesApplyConfig(R"({"entities":["shelly/001122334455/light0"],"names":["X"],"favorites":[-1,-1,-1,-1]})", false), "onbekende Shelly geweigerd");
  check(!devicesApplyConfig(R"({"entities":["shelly/a4cf12f45b2c/light0"],"names":["X"],"favorites":[-1,-1,-1,-1]})", true), "Home Assistant kan geen Shelly toevoegen");
  check(devicesApplyConfig(R"({"entities":["shelly/a4cf12f45b2c/light0","light.keuken","shelly/a4cf12f45b2d/light0","shelly/ec62608a0b0c/relay1","shelly/80646fddee01/light0","shelly/a4cf12f45b2e/light0"],"names":["Eettafel","Keuken","Bank","Tuin","TL","Kast"],"favorites":[0,1,3,-1]})", false), "gemengde lijst");
  check(devicesConfigJson() == R"({"entities":["light.keuken"],"names":["Keuken"],"favorites":[-1,0,-1,-1]})", "Home Assistant ziet alleen zijn eigen lampen");
  check(devicesApplyConfig(R"({"entities":["light.gang","light.keuken"],"names":["Gang","Keuken"],"favorites":[-1,1,0,-1]})", true), "nieuwe lijst van Home Assistant");
  check(deviceCount == 7 && !strcmp(devices[favorites[0]].name, "Eettafel") && !strcmp(devices[favorites[1]].name, "Keuken") &&
        !strcmp(devices[favorites[2]].name, "Gang"), "Shelly's en hun sneltoets blijven staan");
  check(devicesConfigJson() == R"({"entities":["light.gang","light.keuken"],"names":["Gang","Keuken"],"favorites":[-1,1,0,-1]})", "precies wat Home Assistant terugverwacht");
  {
    std::string e, n;
    for (int i = 0; i < 17; i++) { e += (i ? ",\"light.a" : "\"light.a") + std::to_string(i) + "\""; n += i ? ",\"A\"" : "\"A\""; }
    check(!devicesApplyConfig(("{\"entities\":[" + e + "],\"names\":[" + n + "],\"favorites\":[-1,-1,-1,-1]}").c_str(), false), "meer dan 16 via Home Assistant geweigerd");
  }
  enum { GANG, KEUKEN, EET, BANK, TUIN, TL, KAST };
  actReset();

  // standen en schakelen, zonder Home Assistant
  check(until([] { for (int i = EET; i <= KAST; i++) if (!devices[i].fresh || !devices[i].known) return false; return true; }), "alle standen binnen");
  check(devices[EET].dimmable && devices[EET].bright == 50 && !devices[TUIN].dimmable, "dimbaar en helderheid");
  actSwitch(EET, true);
  check(idle() && devices[EET].on && toast == "Eettafel aan" && has(log(11), "turn=on"), "Dimmer 2 aan");
  actSwitch(BANK, true);
  check(idle() && devices[BANK].on && toast == "Bank aan", "Dimmer 2 met wachtwoord aan");
  actSwitch(TUIN, true);
  check(idle() && devices[TUIN].on && has(log(13), "Switch.Set?id=1&on=true"), "Pro 3 uitgang 2 aan");
  actSwitch(TL, true);
  check(idle() && devices[TL].on, "Plus-dimmer aan");
  actSwitch(TUIN, true);
  check(idle() && !devices[TUIN].on && toast == "Tuin uit", "Pro 3 uit");
  wait(1500);
  check(devices[EET].on && devices[BANK].on && !devices[TUIN].on && devices[TL].on, "echte standen kloppen daarna nog");
  check(mqtt.empty(), "niets via Home Assistant verstuurd");

  // op de muurschakelaar gedrukt
  httpGet("127.0.0.11", "/light/0?turn=off&brightness=20");
  check(until([] { return !devices[EET].on && devices[EET].bright == 20; }), "wijziging van buitenaf zichtbaar");

  // dimmen: vlot, zonder ophoping
  httpGet("127.0.0.11", "/reset");
  for (int i = 0; i < 12; i++) { actDim(EET, 5); wait(100); }
  check(idle() && devices[EET].on && devices[EET].bright == 80, "dimmen naar 80%");
  std::string l = log(11);
  check(has(l, "brightness=80"), "laatste waarde aangekomen");
  wait(1200);
  check(devices[EET].bright == 80, "springt niet terug");

  // timers
  for (int i : {EET, TL}) {
    actTimerIn(i, 60);
    check(idle() && until([&] { return devices[i].timerAt; }), "timer gestart");
    wait(1200);
    long left = (long)devices[i].timerAt - time(nullptr);
    check(left > 3580 && left <= 3601, "resttijd klopt");
    actDim(i, -10);
    wait(1500);
    left = (long)devices[i].timerAt - time(nullptr);
    check(left > 3570 && left <= 3601, "dimmen laat de timer lopen");
    actTimerStop(i);
    check(idle() && !devices[i].timerAt && toast == "Timer gestopt", "timer gestopt");
    wait(1200);
    check(!devices[i].timerAt && devices[i].on, "timer echt weg, lamp blijft aan");
  }
  actTimerAt(TL, 700);
  check(idle() && has(log(14), "toggle_after=5400") , "uit om een tijdstip");
  actTimerIn(TUIN, 5);
  check(idle() && toast == "Lamp is al uit" && !devices[TUIN].on, "timer zet een lamp die uit is niet aan");
  clockOk = false;
  toast = "";
  actTimerAt(TL, 700);
  check(toast == "Klok nog onbekend", "geen klok: eerlijk melden");
  clockOk = true;
  httpGet("127.0.0.16", "/light/0?turn=on&timer=900");
  check(until([] { return devices[KAST].timerAt != 0; }), "timer van een ander zichtbaar");
  actTimerStop(KAST);
  check(idle() && toast == "Timer gestopt" && has(log(16), "timer=0"), "timer die blijft staan alsnog gestopt");

  // Home Assistant ernaast
  ha = true;
  devicesParseStates(R"([{"entity_id":"light.gang","state":"off"},{"entity_id":"light.keuken","state":"on","dimmable":true,"brightness":30}])");
  actSwitch(GANG, true);
  wait(30);
  check(!mqtt.empty() && has(mqtt.back(), "light.gang") && has(mqtt.back(), "turn_on"), "lamp van Home Assistant gaat nog via Home Assistant");
  uint32_t t = real();
  actSwitch(EET, true);
  check(until([] { return !actPending(2); }, 3000) && real() - t < 500, "Shelly wacht niet op Home Assistant");
  ha = false;
  actReset();

  // wachtwoord gewijzigd op de Shelly
  // ander apparaat op hetzelfde adres: nooit schakelen, en geen wachtwoord sturen
  probe("127.0.0.18", "");
  check(devicesApplyConfig(R"({"entities":["shelly/a4cf12f45b2f/light0","shelly/a4cf12f45b2c/light0"],"names":["Gang","Eettafel"],"favorites":[0,-1,-1,-1]})", false), "lijst voor verhuizing");
  shellyPrune();
  check(!has(shellyJson(), "a4cf12f45b2d") && has(shellyJson(), "a4cf12f45b2f"), "verwijderde Shelly vergeten");
  actReset();
  check(until([] { return devices[0].known && devices[1].known; }), "beide bereikbaar");
  // de Shelly krijgt een ander IP-adres
  onNetwork = {{"127.0.0.17", "shellydimmer2-F45B2F"}};   // zoekresultaat wijst (fout) naar een andere Shelly
  shellyFind();
  until([] { return has(shellyJson(), "127.0.0.17"); });
  wait(100);
  httpGet("127.0.0.17", "/reset");
  actSwitch(0, true);
  check(idle() && toast == "Andere Shelly op dit IP", "vreemd apparaat op dat adres herkend");
  check(!has(log(17), "turn="), "vreemd apparaat is niet geschakeld");
  onNetwork = {{"127.0.0.18", "shellydimmer2-F45B2F"}};
  shellyFind();
  wait(300);
  toast = "";
  actSwitch(0, true);
  check(idle() && has(log(18), "turn="), "na opnieuw zoeken werkt hij weer");

  // Shelly zonder stroom: de rest blijft vlot
  onNetwork = {{"127.0.0.250", "shellydimmer2-F45B2F"}};
  shellyFind();
  wait(300);
  check(until([] { return !devices[0].known; }, 9000), "lamp zonder stroom wordt weg");
  t = real();
  actSwitch(1, true);
  check(idle() && real() - t < 500, "andere lamp blijft vlot");
  actSwitch(0, true);
  check(idle() && toast == "Reageert niet", "duidelijke melding");
  wifi = false;
  actSwitch(1, true);
  wait(200);
  check(actBusy(), "druk bewaard zonder wifi");
  wifi = true;
  check(idle(), "alsnog verstuurd");

  // ── VEXON ──
  auto vexon = [&](auto f) {
    JsonDocument v;
    until([&] { deserializeJson(v, vexonJson()); return !v["busy"].as<bool>() && f(v); }, 5000);
    return v;
  };
  auto ask = [](const char *p) { return httpGet("127.0.0.21", p).body; };
  check(!vexonFind("http://x/"), "geen webadres als naam");
  check(vexonFind("127.0.0.77"), "zoeken op verkeerd adres");
  check(vexon([](auto &v) { return v["error"].template as<std::string>() != ""; })["error"] == "Geen VEXON gevonden op dit adres.", "geen VEXON");
  check(vexonFind("vexon.local"), "zoeken op naam");
  JsonDocument v = vexon([](auto &v) { return v["fingerprint"].template is<const char *>(); });
  check(v["fingerprint"].as<std::string>().size() == 95 && !v["paired"].as<bool>(), "vingerafdruk getoond");
  vexonPair("0000 0000");
  check(vexon([](auto &v) { return v["error"].template as<std::string>() != ""; })["error"] == "Deze code klopt niet.", "foute code: uitleg van VEXON zelf");
  vexonPair("1234 5678");
  v = vexon([](auto &v) { return v["outputs"].size() > 0; });
  check(v["paired"] == true && v["outputs"].size() == 5 && v["outputs"][0]["dim"] == true && v["outputs"][4]["name"] == "Poort", "gekoppeld, lijst met uitgangen");
  check(!has(vexonJson(), "tok-123"), "token komt nooit terug");
  probe("127.0.0.11", ""); probe("127.0.0.13", "Zeer:Geheim"); probe("127.0.0.12", "gehéim #1");
  check(devicesApplyConfig(R"({"entities":["vexon/A4CF12F45B2C/0","vexon/esp_puls/0","vexon/EC62608A0B0C/1","matter/1","shelly/a4cf12f45b2d/light0","shelly/ec62608a0b0c/relay0"],"names":["Eettafel","Poort","Tuin","Film","Bank","Schuur"],"favorites":[0,-1,-1,3],"routes":[0,0,0,0,0,0]})", false), "lijst met vier soorten");
  check(!devicesApplyConfig(R"({"entities":["vexon/../x/0"],"names":["X"],"favorites":[-1,-1,-1,-1]})", false) &&
        !devicesApplyConfig(R"({"entities":["matter/5"],"names":["X"],"favorites":[-1,-1,-1,-1]})", false), "onzin geweigerd");
  shellyPrune();
  check(has(shellyJson(), "a4cf12f45b2c"), "Shelly achter een VEXON-lamp blijft bekend");
  check(devicesApplyConfig(R"({"entities":["light.x"],"names":["X"],"favorites":[-1,-1,-1,-1]})", true) && deviceCount == 7, "Home Assistant laat de rest staan");
  check(devicesApplyConfig(R"({"entities":["vexon/A4CF12F45B2C/0","vexon/esp_puls/0","vexon/EC62608A0B0C/1","matter/1","shelly/a4cf12f45b2d/light0","shelly/ec62608a0b0c/relay0"],"names":["Eettafel","Poort","Tuin","Film","Bank","Schuur"],"favorites":[0,-1,-1,3]})", false), "weer terug");
  actReset();
  check(until([] { return devices[0].known && devices[1].fresh && !devices[1].known && devices[2].known; }), "standen uit VEXON");
  check(devices[0].dimmable && devices[0].bright == 40, "helderheid uit VEXON");
  httpGet("127.0.0.11", "/light/0?turn=off");
  httpGet("127.0.0.11", "/reset");
  actSwitch(0, true);
  check(idle() && toast == "Eettafel aan" && has(ask("/log"), R"(["A4CF12F45B2C", "0", {"aan": true}])"), "aan via VEXON");
  check(!has(log(11), "turn"), "en niet ook nog rechtstreeks");
  actDim(0, 20);
  check(idle() && has(ask("/log"), R"({"helderheid": 60})"), "dimmen via VEXON");
  check(actCanTimer(0) && !actCanTimer(1) && !actCanTimer(3), "timer alleen als de Shelly zelf bekend is");
  httpGet("127.0.0.11", "/light/0?turn=on");
  actTimerIn(0, 30);
  check(idle() && has(log(11), "timer=1800"), "timer van een VEXON-lamp loopt in de Shelly");
  ask("/uit");
  actSwitch(0, true);
  check(idle() && toast == "Eettafel uit" && has(log(11), "turn=off"), "VEXON weg: rechtstreeks naar de Shelly");
  t = real();
  actSwitch(0, true);
  check(idle() && real() - t < 700 && has(log(11), "turn=on"), "daarna meteen rechtstreeks");
  actSwitch(1, true);
  check(idle() && toast == "VEXON reageert niet", "lamp zonder andere weg: duidelijke melding");
  ask("/aan");
  check(until([] { return vexonOnline(); }, 17000), "VEXON komt vanzelf terug");
  ask("/intrekken");
  check(until([] { return vexonDown(); }) && has(vexonJson(), "Koppel VEXON opnieuw"), "ingetrokken in VEXON Config");

  // ── Matter ──
  actSwitch(3, true);
  wait(300);
  check(actBusy() && !pressed, "Matter: wacht tot de hub luistert");
  hub = true;
  check(idle() && pressed == 1 && toast == "Film gedrukt", "Matter-knop 1");

  // ── klaarzetten voor zonder thuiswifi ──
  auto staat = [](int n) { char ip[20]; snprintf(ip, sizeof(ip), "127.0.0.%d", n); JsonDocument d; deserializeJson(d, httpGet(ip, "/staat").body); return d; };
  auto stepsDone = [] { return until([] { return !has(shellyJson(), "bezig"); }, 15000); };
  check(optionsApply(R"({"ble":true,"net":true})") && !optionsApply(R"({"matter":true})"), "Matter en Bluetooth sluiten elkaar uit");
  check(!shellySetBle("a4cf12f45b2d", true), "Gen1 heeft geen Bluetooth");
  check(shellySetBle("ec62608a0b0c", true) && stepsDone(), "script installeren");
  JsonDocument st = staat(13);
  check(st["scripts"]["1"]["running"] == true && st["scripts"]["1"]["enable"] == true && st["scripts"]["1"]["code"] == bleScript(), "script staat er heel op en draait");
  check(shellySetBle("ec62608a0b0c", true) && stepsDone() && staat(13)["scripts"].size() == 1, "nog eens: geen dubbel script");
  check(!shellyPrepareNet("a4cf12f45b2d"), "Gen1 kan geen hoofd-Shelly zijn");
  check(shellyPrepareNet("ec62608a0b0c") && stepsDone(), "Shelly-netwerk klaarzetten");
  st = staat(13);
  std::string pass = st["ap"]["pass"], ssid = st["ap"]["ssid"];
  check(st["ap"]["is_open"] == false && st["ap"]["range_extender"]["enable"] == true && pass.size() == 16, "hoofd-Shelly: netwerk met wachtwoord");
  check(staat(12)["sta1"]["ssid"] == ssid && staat(12)["sta1"]["key"] == pass, "dimmer: reservewifi ingesteld");
  check(!has(shellyJson(), pass.c_str()), "netwerkwachtwoord komt niet op de webpagina");
  shellyLoad();
  char s1[33] = "", p1[65] = "";
  check(shellyMainNet(s1, p1) && ssid == s1 && pass == p1, "bewaard in het geheugen");

  // ── zonder thuiswifi ──
  wifi = false; missing = false;
  shellyPrune();
  wait(100);
  air.clear();
  actSwitch(5, true);
  wait(300);
  check(air.empty(), "eerst nog even op de thuiswifi wachten");
  missing = true;
  check(until([] { return air.size() == 1; }) && toast != "Schuur: verstuurd", "dan via Bluetooth");
  check(idle() && toast == "Schuur: verstuurd", "eerlijk: verstuurd, niet zeker aan");
  actSwitch(4, true);
  wait(200);
  check(actBusy() && actWantsNet(s1, p1) && ssid == s1, "dimmer vraagt om het Shelly-netwerk");
  wifi = true; net = ssid;
  check(idle() && (toast == "Bank aan" || toast == "Bank uit"), "dimmer gevonden en geschakeld op het Shelly-netwerk");
  actSwitch(5, true);
  check(idle() && has(toast, "Schuur ") && air.size() == 1, "op dit netwerk is de Pro 3 ook via wifi te bereiken");
  devices[5].route = ROUTE_BLE;
  actSwitch(5, true);
  check(idle() && air.size() == 2, "route alleen Bluetooth");
  devices[5].on = true;
  actTimerIn(5, 45);
  check(idle() && air.size() == 3, "timer via Bluetooth");
  wifi = false; net = ""; devices[5].route = ROUTE_WIFI;
  actSwitch(5, true);
  wait(300);
  check(air.size() == 3 && actWantsNet(s1, p1), "route alleen wifi gebruikt geen Bluetooth");
  actReset();
  check(!actWantsNet(s1, p1), "niets te doen");

  // berichten voor de test van het script (test_script.js)
  if (argc > 1) {
    FILE *f = fopen(argv[1], "w");
    Preferences p;
    p.begin("ble", false);
    p.putUInt("n", 5);
    std::string code = bleScript();
    JsonDocument o;
    o["code"] = code;
    air.clear();
    auto one = [&](bool light, uint8_t ch, BleAct a, uint16_t val) {
      fakeMillis = real() + 2000 * (air.size() + 1);
      bleLoop();
      bleSend("ec62608a0b0c", light, ch, a, val);
    };
    one(false, 0, BleAct::On, 0); one(false, 1, BleAct::Toggle, 0); one(true, 0, BleAct::Bright, 37);
    one(false, 0, BleAct::TimerMinutes, 1440); one(false, 0, BleAct::TimerStop, 0); one(false, 0, BleAct::Off, 0);
    for (auto &a : air) o["air"].add(a);
    std::string out;
    serializeJson(o, out);
    fputs(out.c_str(), f);
    fclose(f);
  }

  printf("%d controles, %d fout\n", checks, fails);
  fflush(stdout);
  _Exit(fails != 0);
}
