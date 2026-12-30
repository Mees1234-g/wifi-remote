// Draait de echte schermcode met nep-verbinding en controleert de bediening.
// Schrijft van elk scherm een plaatje (PBM) naar de opgegeven map.
#include <Arduino.h>
#include <U8g2lib.h>
#include <vector>
#include "remote_actions.h"
#include "remote_charge.h"
#include "remote_devices.h"
#include "remote_keylogic.h"
#include "remote_power.h"
#include "remote_settings.h"
#include "remote_options.h"
#include "remote_shelly.h"
#include "remote_state.h"
#include "remote_ui.h"

uint32_t fakeMillis = 1000;
RuntimeState rt;
Settings settings;
static U8G2 screen;
U8G2 *oled = &screen;
static bool online = true, wifi = true, answer = true;
static uint8_t clients = 0;
static const char *extra = "";        // bv. ,"confirmed":true
static const char *ackState = "on";   // Home Assistant kan hier nog de oude stand melden
static std::vector<std::string> sent;
static KeyLogic keys;
static uint16_t raw = 0;
static int fails = 0, shots = 0, checks = 0;
static std::string dir;
static uint32_t epoch = 1798300000;

bool haConnected() { return online; }
bool shellyKnown(const char *) { return true; }
bool shellySend(uint16_t, const char *, Path, const char *, int32_t, uint32_t) { return true; }
Path shellyPath(const char *, uint8_t) { return Path::Wifi; }
bool shellyNeedsNet(const char *, uint8_t, char *, char *) { return false; }
bool vexonSend(uint16_t, uint8_t, const char *, int32_t) { return true; }
bool vexonPaired() { return true; }
bool vexonDown() { return false; }
bool matterPress(uint8_t) { return true; }
static bool missing = false;
bool wlanHome() { return wifi; }
bool wlanHomeMissing() { return missing; }
void haClearNotify() { sent.push_back("gelezen"); }
bool wlanConnected() { return wifi; }
uint8_t wlanApClients() { return clients; }
String wlanApSsid() { return "Afstandsbed-A1B2"; }
String wlanApIp() { return "192.168.4.1"; }
String wlanIp() { return "192.168.178.123"; }
uint32_t clockEpoch() { return epoch; }
uint32_t clockNext(uint16_t) { return epoch + 60; }
int clockMinutes() { return 16 * 60 + 33; }
uint32_t hwKeyHeldMs(uint8_t k) { return keys.heldMs(k, fakeMillis); }
bool haPublish(const char *, const char *p) {
  sent.push_back(p);
  return true;
}

static uint8_t byteCb(u8x8_t *, uint8_t, uint8_t, void *) { return 1; }
static void run(uint32_t ms) {
  for (uint32_t t = 0; t < ms; t += 10) {
    fakeMillis += 10;
    keys.feed(raw, fakeMillis, [](KeyEvent e) { uiHandleKey(e.key, e.type); });
    size_t before = sent.size();
    actLoop();
    if (answer)
      for (size_t i = before; i < sent.size(); i++) {
        int id;
        if (sscanf(sent[i].c_str(), "{\"id\":%d", &id) == 1) {
          char a[140];
          snprintf(a, sizeof(a), "{\"id\":%d,\"ok\":true,\"state\":\"%s\"%s}", id, ackState, extra);
          actAck(a);
        }
      }
  }
}
static void press(uint8_t k, uint32_t ms = 80) {
  raw = 1u << k;
  run(ms);
  raw = 0;
  run(60);
}
static void shot(const char *name) {
  uiDraw();
  char p[300];
  snprintf(p, sizeof(p), "%s/%02d_%s.pbm", dir.c_str(), shots++, name);
  FILE *f = fopen(p, "w");
  fprintf(f, "P1\n128 64\n");
  uint8_t *b = u8g2_GetBufferPtr(&screen.u);
  for (int y = 0; y < 64; y++, fputc('\n', f))
    for (int x = 0; x < 128; x++) fputs(b[y / 8 * 128 + x] >> (y & 7) & 1 ? "1 " : "0 ", f);
  fclose(f);
}
static void check(bool ok, const char *what) {
  checks++;
  if (!ok) { fails++; printf("FOUT: %s\n", what); }
}
static bool lastHas(const char *s) { return !sent.empty() && sent.back().find(s) != std::string::npos; }

int main(int argc, char **argv) {
  dir = argc > 1 ? argv[1] : ".";
  u8g2_Setup_ssd1306_i2c_128x64_noname_f(&screen.u, U8G2_R0, byteCb, byteCb);
  settings.code = "k7m4x9tq";
  rt.batPct = 78;
  rt.vbat = 3.98f;
  rt.wifiBars = 3;
  rt.connecting = false;
  rt.linked = true;

  uiBegin();
  shot("geen_lampen");
  press(KEY_OK); press(KEY_OK, 800); press(KEY_F1);
  check(sent.empty(), "zonder lampen wordt er niets verstuurd");
  shot("f1_leeg");

  check(devicesApplyConfig(R"({"entities":["light.woonkamer","light.keuken","light.eettafel","switch.buiten","light.slaapkamer","switch.hal","switch.tuin","light.bureau"],"names":["Woonkamer","Keuken","Eettafel","Buitenlamp","Slaapkamer ouders boven","Hal","Tuin","Café"],"favorites":[0,2,3,-1],"groups":[0,0,0,0,0,0,0,0]})", false), "goede lijst");
  check(!devicesApplyConfig(R"({"entities":["lock.voordeur"],"names":["Deur"],"favorites":[0,-1,-1,-1]})", false), "slot geweigerd");
  check(!devicesApplyConfig(R"({"entities":["light.a","light.a"],"names":["A","A"],"favorites":[0,-1,-1,-1]})", false), "dubbele geweigerd");
  check(!devicesApplyConfig("onzin", false), "onzin geweigerd");
  check(deviceCount == 8, "lijst blijft staan na een foute lijst");
  uiDevicesChanged();
  const char *states = R"([{"entity_id":"light.woonkamer","state":"on","dimmable":true,"brightness":70},{"entity_id":"light.keuken","state":"off","dimmable":true},{"entity_id":"light.eettafel","state":"on","dimmable":true,"brightness":40},{"entity_id":"switch.buiten","state":"unavailable"},{"entity_id":"light.slaapkamer","state":"on","dimmable":true,"brightness":100},{"entity_id":"switch.hal","state":"off"},{"entity_id":"switch.tuin","state":"off"},{"entity_id":"light.bureau","state":"off"}])";

  // net wakker: standen nog niet zeker, dus omzetten
  size_t n0 = sent.size();
  press(KEY_F1);
  check(sent.size() == n0, "eerst wachten op de echte standen");
  devicesParseStates(states);
  run(50);
  check(lastHas("turn_off") && lastHas("light.woonkamer"), "lamp was aan: dus uit");
  shot("melding_uit");
  check(!devices[0].on, "oude stand in de bevestiging wordt genegeerd");
  devicesParseStates(states);
  check(!devices[0].on, "late oude stand springt niet terug");
  run(3200);
  check(devices[0].on, "blijft HA erbij, dan alsnog overnemen");
  run(2500);
  shot("lampen");
  press(KEY_DOWN);
  answer = false;
  press(KEY_OK);
  check(lastHas("turn_on") && lastHas("light.keuken"), "OK zet keuken aan");
  shot("bezig");
  size_t n = sent.size();
  press(KEY_OK);
  check(sent.size() == n, "tweede druk tijdens wachten stuurt niets dubbel");
  run(8200);
  shot("geen_antwoord");
  check(!actBusy(), "wachtrij leeg na geen antwoord");
  answer = true;
  run(2500);
  press(KEY_OK);
  check(devices[1].on, "bevestigd: keuken aan");
  shot("tip_vasthouden");
  run(2500);
  press(KEY_DOWN);
  press(KEY_DOWN);
  shot("lamp_weg");
  press(KEY_DOWN, 1500);
  shot("onderaan");
  press(KEY_UP, 3000);
  raw = 1u << KEY_OK; run(400); shot("blijf_vasthouden"); run(300); raw = 0; run(50);
  shot("menu_aan_uit");
  press(KEY_DOWN);
  shot("dimmen");
  n = sent.size();
  press(KEY_RIGHT, 1200);
  run(400);
  check(devices[0].bright == 100 && lastHas("\"percent\":100"), "dimmen tot 100");
  check(sent.size() - n <= 6, "dimmen stuurt niet elke stap");
  press(KEY_DOWN);
  shot("uit_over");
  press(KEY_RIGHT); press(KEY_RIGHT);
  press(KEY_OK);
  check(lastHas("\"minutes\":60"), "timer 60 min");
  shot("timer_gestart");
  devices[0].timerAt = epoch + 3600;
  run(2500);
  shot("timer_loopt");
  press(KEY_OK);
  check(lastHas("timer_cancel") && !devices[0].timerAt, "timer stoppen");
  press(KEY_DOWN);
  run(2500);
  shot("uit_om");
  press(KEY_LEFT);
  press(KEY_OK);
  check(lastHas("\"time\":\"22:45\""), "uit om 22:45");
  press(KEY_OK, 800);
  devices[0].timerAt = epoch + 600;
  run(2500);
  shot("lamp_met_timer");
  devices[0].timerAt = 0;

  // zonder dimmen geen helderheid
  for (int i = 0; i < 5; i++) press(KEY_DOWN);
  press(KEY_OK, 800);
  shot("schakelaar_menu");
  press(KEY_OK, 800);
  for (int i = 0; i < 9; i++) press(KEY_UP);

  // tabbladen verschijnen alleen als er iets is
  press(KEY_LEFT);
  shot("uitleg");
  press(KEY_DOWN, 1200);
  shot("uitleg_onder");
  press(KEY_RIGHT);
  mediaParse(R"({"state":"playing","title":"Een heel lang nummer met een lange titel","artist":"Björk & vrienden","volume":35})");
  energyParse(R"({"power":340,"today":6.2})");
  climateParse(R"({"temp":20.6,"humidity":52,"outside":null})");
  notifyParse(R"({"title":"Wasmachine klaar","message":"Het programma is om 16:20 afgelopen, haal hem leeg"})");
  press(KEY_RIGHT); press(KEY_RIGHT);
  shot("muziek_naam");
  run(3500);
  shot("muziek");
  press(KEY_UP); press(KEY_UP); run(300);
  check(lastHas("volume_set") && lastHas("45"), "volume harder");
  press(KEY_OK);
  check(lastHas("media_play_pause"), "pauze");
  press(KEY_OK, 800);
  shot("muziek_nummers");
  press(KEY_RIGHT);
  check(lastHas("media_next_track"), "volgend nummer");
  n = sent.size();
  raw = 1u << KEY_LEFT; run(1300);
  shot("muziek_spoelen");
  check(sent.size() == n && actSeeking() < 0, "spoelen telt op tot je loslaat");
  raw = 0; run(700);
  check(sent.size() == n + 1 && lastHas("media_seek_by") && lastHas("\"seconds\":-"), "een keer verstuurd, geen vorig nummer");
  press(KEY_OK);
  press(KEY_RIGHT); run(1600);
  shot("huis");
  press(KEY_RIGHT); run(1600);
  shot("melding");
  press(KEY_OK);
  check(sent.back() == "gelezen" && !infoNotify.valid, "melding gelezen");
  shot("na_melding");

  rt.charging = true;
  uiToggleSettings();
  shot("instellingen_laadt");
  rt.charging = false;
  shot("instellingen");
  press(KEY_DOWN); press(KEY_DOWN); press(KEY_DOWN); press(KEY_OK);
  check(powerBigText(), "grote letters aan");
  // accu ijken
  auto near = [](float a, float b) { return std::fabs(a - b) < 0.005f; };
  press(KEY_DOWN); press(KEY_DOWN);
  rt.vbat = 4.10f;
  rt.charging = true;
  press(KEY_OK); press(KEY_OK);
  check(near(powerBatteryFull(), 4.20f), "ijken kan niet aan de lader");
  rt.charging = false;
  rt.vbat = 3.70f;
  press(KEY_OK); press(KEY_OK);
  check(near(powerBatteryFull(), 4.20f), "halfvolle accu kan niet als vol");
  shot("accu_niet_vol");
  run(4500);
  rt.vbat = 4.05f;
  press(KEY_OK);
  check(near(powerBatteryFull(), 4.20f), "een keer OK doet nog niets");
  shot("accu_vraag");
  press(KEY_OK);
  shot("accu_vol");
  check(near(powerBatteryFull(), 4.05f), "4,05 V telt nu als vol");
  check(near(powerCurveVolts(4.05f), 4.20f) && near(powerCurveVolts(3.30f), 3.30f), "bovenkant schuift, leeg blijft leeg");
  check(!powerSetMeasuredVolts(4.05f, 3.0f) && !powerSetMeasuredVolts(4.05f, 0), "onzinmeting geweigerd");
  check(powerSetMeasuredVolts(4.05f, 4.17f) && near(powerBatteryFull(), 4.17f), "multimeter: 100%-punt schuift mee");
  run(2500);
  press(KEY_DOWN);
  shot("instellingen_onder");
  press(KEY_OK, 800);
  shot("grote_letters");
  powerSetBigText(false);

  rt.charging = true;
  uiShowCharging();
  shot("opladen_groot");
  run(5200);
  notifyParse(R"({"title":"Test","message":"Test"})");
  run(2500);
  shot("aan_de_lader");
  rt.wifiBars = 2; shot("wifi_lader_goed");
  rt.wifiBars = 1; shot("wifi_lader_zwak");
  rt.wifiBars = 3;
  online = rt.linked = false; rt.connecting = true;
  shot("lader_verbinden");
  rt.connecting = false;
  shot("lader_geen_wifi");
  online = rt.linked = true; rt.charging = false; infoNotify.valid = false;
  online = rt.linked = false; rt.connecting = true;
  press(KEY_F2);
  shot("verbinden");
  check(actBusy(), "druk bewaard tijdens verbinden");
  online = rt.linked = true; run(50);
  check(lastHas("light.eettafel"), "alsnog verstuurd");
  online = wifi = rt.linked = false; rt.connecting = false;
  press(KEY_OK);
  run(20200);
  shot("geen_wifi");
  check(!actBusy(), "opgegeven na 20 s");
  online = wifi = rt.linked = true;
  rt.batPct = 8;
  fakeMillis = fakeMillis / 1000 * 1000 + 2500;
  uiToast("Accu bijna leeg");
  shot("accu_laag");
  uiMessage("Accu is leeg", "Sluit de USB-lader aan");

  rt.setupMode = true;
  shot("koppelen");
  clients = 1;
  shot("koppelen_verbonden");
  n = sent.size();
  press(KEY_OK); press(KEY_F1);
  check(sent.size() == n, "geen lampen schakelen tijdens koppelen");
  rt.setupMode = false;

  // na het slapen meteen de laatste standen
  devicesSaveRtc();
  bool on2 = devices[2].on;
  devices[2].on = !on2; devices[0].bright = 1;
  devicesLoadRtc();
  check(devices[2].on == on2 && devices[0].bright == 100, "standen bewaard");
  uiBegin();
  shot("na_slapen");

  // keuzes van de webpagina
  optionsLoad();
  check(devicesApplyConfig(R"({"entities":["vexon/esp/0","matter/2","shelly/a4cf12f45b2c/light0"],"names":["Poort","Film kijken","Eettafel"],"favorites":[0,-1,-1,-1],"routes":[0,0,2]})", false), "lijst met andere bronnen");
  check(devices[2].route == ROUTE_BLE, "route bewaard");
  uiDevicesChanged();
  for (int i = 0; i < 9; i++) press(KEY_UP);
  devicesReport(devices[0], true, true, false, 0, 0);
  devicesReport(devices[2], true, true, true, 60, 0);
  run(2500);
  shot("bronnen");
  press(KEY_OK, 800);
  shot("menu_schakelaar");
  n = sent.size();
  press(KEY_OK);
  check(sent.size() == n && actTarget(0) == 0, "aan/uit in het menu, ook zonder dimmen");
  actReset();
  press(KEY_OK, 800);
  press(KEY_DOWN);
  press(KEY_OK);
  shot("matter_gedrukt");
  press(KEY_DOWN);
  check(optionsApply(R"({"timers":false,"help":false,"ble":true})"), "timers en uitleg uit");
  press(KEY_OK, 800);
  run(2500);
  shot("menu_zonder_timers");
  press(KEY_DOWN);
  press(KEY_OK, 800);
  press(KEY_RIGHT);
  missing = true; rt.linked = wifi = false; rt.wifiBars = 0;
  run(2500);
  shot("bluetooth");
  missing = false; rt.linked = wifi = true;
  devicesLoadNvs();
  check(deviceCount == 3 && devices[2].route == ROUTE_BLE && !strcmp(devices[1].name, "Film kijken"), "alles bewaard in het flashgeheugen");

  // tabblad Apparaten, eigen namen en terugmelding
  answer = true;
  rt.wifiBars = 3; rt.batPct = 60;
  optionsApply(R"({"help":true})");
  check(devicesApplyConfig(R"({"entities":[],"names":[],"favorites":[-1,-1,-1,-1]})", false), "lege lijst");
  check(devicesApplyConfig(R"({"entities":["light.a","switch.koffie","light.b","switch.kerst","switch.pomp","switch.radio"],"names":["Bank","Koffie","Lamp naast de grote kast","Kerstboom","Pomp","Radio"],"favorites":[0,1,-1,-1]})", true), "lijst uit Home Assistant");
  check(devices[1].group == GROUP_DEVICE && devices[2].group == GROUP_LAMP, "schakelaars vanzelf bij Apparaten");
  for (int i = 0; i < deviceCount; i++) devicesReport(devices[i], true, false, i == 0, 40, 0);
  uiDevicesChanged();
  uiBegin();
  for (int i = 0; i < 5; i++) press(KEY_UP);
  extra = ",\"confirmed\":true";
  press(KEY_OK);
  check(lastHas("light.a") && devices[0].on, "OK op de eerste lamp");
  press(KEY_DOWN);
  run(2500);
  shot("lange_naam");
  run(1500);
  shot("lange_naam_loopt");
  press(KEY_OK);
  check(lastHas("light.b"), "omlaag slaat het apparaat over");
  press(KEY_DOWN);
  press(KEY_OK);
  check(lastHas("light.b"), "onderaan de lampen is het einde");
  press(KEY_RIGHT);
  shot("apparaten_naam");
  run(2500);
  press(KEY_DOWN);
  press(KEY_OK);
  check(lastHas("switch.kerst") && lastHas("turn_on") && devices[3].on, "apparaat aanzetten");
  shot("apparaten");
  press(KEY_LEFT);
  press(KEY_OK, 800);
  press(KEY_OK);
  check(lastHas("light.b"), "elk tabblad onthoudt zijn eigen keuze");
  press(KEY_OK, 800);
  press(KEY_F1, 900);
  check(lastHas("light.a") && lastHas("turn_off") && !devices[0].on, "F1 lang indrukken schakelt ook");
  // de lamp reageert niet: niet doen alsof
  run(2500);
  extra = ",\"confirmed\":false"; ackState = "off";
  press(KEY_F1);
  check(!devices[0].on, "lamp reageert niet: blijft uit staan");
  shot("reageert_niet");
  extra = ""; answer = false;
  press(KEY_F1);
  check(actPending(0) && actTarget(0) == 1, "onderweg naar aan");
  press(KEY_UP);
  run(2300);
  fakeMillis = fakeMillis / 320 * 320; shot("onderweg_1");
  fakeMillis += 160; shot("onderweg_2");
  devicesReport(devices[0], true, true, true, 40, 0);
  run(20);
  check(!actPending(0) && devices[0].on, "de echte stand van de lamp telt als bevestiging");
  devicesReport(devices[0], true, false, true, 40, 0);
  check(!devices[0].on, "daarna volgt hij Home Assistant meteen");
  press(KEY_F1);
  actAck((std::string("{\"ok\":false,\"why\":\"Niet bereikbaar in HA\",\"id\":") + sent.back().substr(6, sent.back().find(',') - 6) + "}").c_str());
  shot("reden");
  check(!actPending(0), "reden uit Home Assistant");
  answer = true; ackState = "on";
  devicesSaveRtc();
  for (int i = 0; i < deviceCount; i++) devices[i].fresh = false;
  devicesLoadRtc();
  uiBegin();
  run(2500);
  shot("nog_niet_zeker");
  // zes tabbladen
  infoMedia.valid = infoEnergy.valid = infoNotify.valid = true;
  shot("alle_tabbladen");
  press(KEY_RIGHT);
  shot("alle_tabbladen_naam");
  infoMedia.valid = infoEnergy.valid = infoClimate.valid = infoNotify.valid = false;
  check(devicesApplyConfig(R"({"entities":["light.a","switch.koffie"],"names":["Zithoek","Senseo"],"favorites":[0,1,-1,-1],"groups":[1,1]})", false) && devices[0].group == GROUP_DEVICE && !strcmp(devices[1].name, "Senseo"), "zelf kiezen en hernoemen");
  check(devicesApplyConfig(R"({"entities":["light.a","switch.koffie"],"names":["Zithoek","Senseo"],"favorites":[0,1,-1,-1]})", true) && devices[0].group == GROUP_DEVICE, "Home Assistant laat de indeling staan");
  devicesLoadNvs();
  check(devices[0].group == GROUP_DEVICE && !strcmp(devices[0].name, "Zithoek"), "bewaard");
  uiDevicesChanged();
  run(300);
  shot("alleen_apparaten");
  {
    std::string e, m, g;
    for (int i = 0; i < 24; i++) {
      std::string q = i ? "," : "";
      e += q + (i < 16 ? "\"light.l" + std::to_string(i) + "\"" : "\"vexon/x/" + std::to_string(i - 16) + "\"");
      m += q + "\"L" + std::to_string(i) + "\"";
    }
    check(devicesApplyConfig(("{\"entities\":[" + e + "],\"names\":[" + m + "],\"favorites\":[23,-1,-1,-1]}").c_str(), false) && deviceCount == 24, "24 lampen");
    devicesReport(devices[23], true, true, false, 0, 0);
    devicesSaveRtc();
    devices[23].on = devices[23].known = false;
    devicesLoadRtc();
    check(devices[23].on && devices[23].known, "ook nummer 24 wordt onthouden");
    uiDevicesChanged();
    uiBegin();
    press(KEY_DOWN, 6000);
    press(KEY_OK);
    check(devices[23].on == false || actPending(23), "nummer 24 te kiezen");
  }

  // zes pagina's, aan te vinken op de webpagina
  check(optionsApply(R"({"lamps":true,"devices":true,"media":true,"house":true,"notify":true,"help":true,"ha":true})"), "alle pagina's aan");
  devicesApplyConfig(R"({"entities":["light.a"],"names":["Bank"],"favorites":[0,-1,-1,-1],"groups":[0]})", false);
  devicesReport(devices[0], true, false, false, 0, 0);
  infoMedia.valid = infoEnergy.valid = infoClimate.valid = infoNotify.valid = false;
  uiDevicesChanged();
  uiBegin();
  run(2500);
  shot("zes_lampen");
  const char *names[] = {"zes_apparaten_leeg", "zes_muziek_leeg", "zes_huis_leeg", "zes_meldingen_leeg", "zes_uitleg"};
  for (const char *name : names) {
    press(KEY_RIGHT);
    if (name == names[3]) shot("zes_naam");
    if (name == names[1]) {                        // speler stopt tijdens vorige/volgende
      infoMedia.valid = infoMedia.active = true; press(KEY_OK, 800);
      infoMedia.valid = infoMedia.active = false;
      press(KEY_RIGHT); press(KEY_LEFT);
    }
    run(2500);
    n = sent.size();
    if (name != names[4]) { press(KEY_OK); press(KEY_OK, 800); press(KEY_DOWN); }
    check(sent.size() == n, "lege pagina doet niets");
    run(2500);
    shot(name);
  }
  rt.charging = true; shot("zes_opladen"); rt.charging = false;
  press(KEY_RIGHT);
  press(KEY_OK);
  check(lastHas("light.a"), "na zes pagina's weer bij de lampen");
  infoNotify.valid = true; run(2500); shot("zes_nieuwe_melding"); infoNotify.valid = false;
  optionsApply(R"({"lamps":false,"media":false,"house":false,"notify":false,"help":false})");
  run(2500);
  shot("alleen_pagina_apparaten");
  optionsApply(R"({"devices":false,"media":true,"ha":false})");
  run(100);
  press(KEY_RIGHT); press(KEY_LEFT);
  n = sent.size();
  press(KEY_OK);
  check(sent.size() > n, "nooit zonder pagina: dan toch de lampen");
  optionsApply(R"({"lamps":true,"devices":true,"media":true,"house":true,"notify":true,"help":true,"ha":true})");

  // video van 29 december: tijdens het dimmen kwam er een stand zonder helderheid
  actReset();
  answer = true; ackState = "on"; extra = ",\"confirmed\":true";
  optionsApply(R"({"timers":true})");
  devicesApplyConfig(R"({"entities":["light.wand","light.nieuw"],"names":["wandlamp","Nieuw"],"favorites":[-1,-1,-1,-1],"groups":[0,0]})", false);
  devicesReport(devices[0], true, true, true, 100, 0);
  devicesReport(devices[1], true, true, false, 0, 0);
  uiDevicesChanged();
  uiBegin();
  press(KEY_UP);
  press(KEY_OK, 800);
  press(KEY_DOWN);
  press(KEY_LEFT);
  devicesReport(devices[0], true, true, false, 0, 0);
  shot("dimmen_stand_zonder_helderheid");
  uint8_t was = devices[0].bright;
  press(KEY_LEFT);
  check(devices[0].bright == was - 5, "blijft op dimmen staan");
  press(KEY_DOWN);
  shot("dimmen_daarna_tijd");
  press(KEY_OK, 800);
  press(KEY_DOWN);
  press(KEY_OK, 800);
  press(KEY_DOWN);                                 // Uit over, lamp nog niet bekend als dimbaar
  devicesReport(devices[1], true, true, true, 60, 0);
  press(KEY_RIGHT);
  shot("tijd_blijft_tijd");
  check(devices[1].bright == 60, "tijdpagina wordt geen dimpagina");
  press(KEY_OK, 800);
  devicesApplyConfig(R"({"entities":["switch.x"],"names":["X"],"favorites":[-1,-1,-1,-1]})", false);
  check(!devices[0].dimmable, "ander apparaat op die plek: opnieuw bepalen");

  // knoppen: weckknop genegeerd, F-toets niet, combinatie geeft geen losse knoppen
  {
    KeyLogic k; int ev = 0; uint32_t t = 0;
    auto cnt = [&](KeyEvent) { ev++; };
    k.ignore(1u << KEY_OK);
    for (int i = 0; i < 80; i++) k.feed(1u << KEY_OK, t += 10, cnt);
    for (int i = 0; i < 5; i++) k.feed(0, t += 10, cnt);
    check(ev == 0, "weckknop doet niets");
    for (int i = 0; i < 5; i++) k.feed(1u << KEY_OK, t += 10, cnt);
    for (int i = 0; i < 5; i++) k.feed(0, t += 10, cnt);
    check(ev == 2, "daarna werkt hij gewoon");
    ev = 0;
    for (int i = 0; i < 100; i++) k.feed((1u << KEY_F1) | (1u << KEY_F2), t += 10, cnt);
    for (int i = 0; i < 5; i++) k.feed(1u << KEY_F2, t += 10, cnt);
    for (int i = 0; i < 5; i++) k.feed(0, t += 10, cnt);
    check(ev == 0, "combinatie geeft geen losse knoppen");
    KeyLogic e; ev = 0;
    e.ignore(1u << KEY_UP);
    e.feed(0, 10, cnt); e.feed(0, 20, cnt); e.feed(1u << KEY_UP, 30, cnt); e.feed(1u << KEY_UP, 40, cnt);
    check(ev == 1, "te vroeg losgelaten weckknop blokkeert de volgende druk niet");
  }
  // laden herkennen: accu met inwendige weerstand, ruis en zendpieken
  srand(7);
  auto noise = [](float a) { return a * (rand() / (float)RAND_MAX * 2 - 1); };
  int wrong = 0, missedOn = 0, missedOff = 0;
  for (int trial = 0; trial < 400; trial++) {
    float res = 0.20f + 0.15f * (rand() / (float)RAND_MAX), ocv = 3.5f + 0.6f * (rand() / (float)RAND_MAX);
    ChargeState st = {};
    ChargeDetect c(st);
    // slaap: 45 mA bij de meting; na gebruik herstelt de accu nog 8 mV
    for (int i = 0; i < 200; i++) c.quiet(ocv - 0.045f * res - 0.008f * expf(-i / 3.0f) - i * 2e-5f + noise(0.003f));
    if (c.charging()) wrong++;
    bool on = false;
    for (int i = 0; i < 2; i++) on |= c.quiet(ocv + 0.055f * res + noise(0.003f));
    if (!on) missedOn++;
    for (int i = 0; i < 60; i++) c.quiet(ocv + 0.055f * res + i * 3e-4f + noise(0.003f));
    if (!c.charging()) wrong++;
    for (int i = 0; i < 2; i++) c.quiet(ocv + 0.018f - 0.045f * res + noise(0.003f));
    if (c.charging()) missedOff++;
    // wakker: 60 mA met zendpieken van 250 mA
    ChargeState st2 = {};
    st2.magic = ChargeDetect::MAGIC;
    ChargeDetect a(st2);
    uint32_t t = 0;
    auto go = [&](int n, bool usb) {
      for (int i = 0; i < n; i++, t += 100) {
        float amp = rand() % 6 ? 0.060f : 0.250f;
        a.awake(ocv - (usb ? -0.055f : amp) * res + noise(0.004f), t);
      }
    };
    go(600, false);
    if (a.charging()) wrong++;
    go(120, true);
    if (!a.charging()) missedOn++;
    go(120, false);
    if (a.charging()) missedOff++;
  }
  printf("laden: %d vals, %d gemist erin, %d gemist eruit (van 800)\n", wrong, missedOn, missedOff);
  check(wrong == 0 && missedOn <= 8 && missedOff <= 8, "laden herkennen op spanning");

  printf("%d controles, %d fout, %d schermen\n", checks, fails, shots);
  return fails;
}
