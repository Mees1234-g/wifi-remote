// Draait de echte schermcode met nep-verbinding en controleert de bediening.
// Schrijft van elk scherm een plaatje (PBM) naar de opgegeven map.
#include <Arduino.h>
#include <U8g2lib.h>
#include <vector>
#include "remote_actions.h"
#include "remote_devices.h"
#include "remote_keylogic.h"
#include "remote_power.h"
#include "remote_settings.h"
#include "remote_state.h"
#include "remote_ui.h"

uint32_t fakeMillis = 1000;
RuntimeState rt;
Settings settings;
static U8G2 screen;
U8G2 *oled = &screen;
static bool online = true, wifi = true, answer = true;
static uint8_t clients = 0;
static std::vector<std::string> sent;
static KeyLogic keys;
static uint16_t raw = 0;
static int fails = 0, shots = 0, checks = 0;
static std::string dir;
static uint32_t epoch = 1798300000;

bool haConnected() { return online; }
void haClearNotify() { sent.push_back("gelezen"); }
bool wlanConnected() { return wifi; }
uint8_t wlanApClients() { return clients; }
String wlanApSsid() { return "Afstandsbed-A1B2"; }
String wlanApIp() { return "192.168.4.1"; }
String wlanIp() { return "192.168.178.123"; }
uint32_t clockEpoch() { return epoch; }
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
          char a[40];
          snprintf(a, sizeof(a), "{\"id\":%d,\"ok\":true}", id);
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
  rt.connecting = false;

  uiBegin();
  shot("geen_lampen");
  press(KEY_OK); press(KEY_OK, 800); press(KEY_F1);
  check(sent.empty(), "zonder lampen wordt er niets verstuurd");
  shot("f1_leeg");

  check(devicesApplyConfig(R"({"entities":["light.woonkamer","light.keuken","light.eettafel","switch.buiten","light.slaapkamer","switch.hal","switch.tuin","light.bureau"],"names":["Woonkamer","Keuken","Eettafel","Buitenlamp","Slaapkamer ouders boven","Hal","Tuin","Café"],"favorites":[0,2,3,-1]})"), "goede lijst");
  check(!devicesApplyConfig(R"({"entities":["lock.voordeur"],"names":["Deur"],"favorites":[0,-1,-1,-1]})"), "slot geweigerd");
  check(!devicesApplyConfig(R"({"entities":["light.a","light.a"],"names":["A","A"],"favorites":[0,-1,-1,-1]})"), "dubbele geweigerd");
  check(!devicesApplyConfig("onzin"), "onzin geweigerd");
  check(deviceCount == 8, "lijst blijft staan na een foute lijst");
  uiDevicesChanged();
  const char *states = R"([{"entity_id":"light.woonkamer","state":"on","dimmable":true,"brightness":70},{"entity_id":"light.keuken","state":"off","dimmable":true},{"entity_id":"light.eettafel","state":"on","dimmable":true,"brightness":40},{"entity_id":"switch.buiten","state":"unavailable"},{"entity_id":"light.slaapkamer","state":"on","dimmable":true,"brightness":100},{"entity_id":"switch.hal","state":"off"},{"entity_id":"switch.tuin","state":"off"},{"entity_id":"light.bureau","state":"off"}])";

  // net wakker: standen nog niet zeker, dus omzetten
  press(KEY_F1);
  check(lastHas("\"toggle\""), "zonder zekere stand: toggle");
  devicesParseStates(states);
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
  press(KEY_RIGHT);
  shot("uitleg");
  press(KEY_DOWN, 1200);
  shot("uitleg_onder");
  press(KEY_RIGHT);
  mediaParse(R"({"state":"playing","title":"Een heel lang nummer met een lange titel","artist":"Björk & vrienden","volume":35})");
  energyParse(R"({"power":340,"today":6.2})");
  climateParse(R"({"temp":20.6,"humidity":52,"outside":null})");
  notifyParse(R"({"title":"Wasmachine klaar","message":"Het programma is om 16:20 afgelopen, haal hem leeg"})");
  press(KEY_RIGHT);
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
  press(KEY_OK);
  press(KEY_RIGHT); run(1600);
  shot("huis");
  press(KEY_RIGHT); run(1600);
  shot("melding");
  press(KEY_OK);
  check(sent.back() == "gelezen" && !infoNotify.valid, "melding gelezen");
  shot("na_melding");

  uiToggleSettings();
  shot("instellingen");
  press(KEY_DOWN); press(KEY_DOWN); press(KEY_OK);
  check(powerBigText(), "grote letters aan");
  press(KEY_DOWN); press(KEY_DOWN);
  shot("instellingen_onder");
  press(KEY_OK, 800);
  shot("grote_letters");
  powerSetBigText(false);

  online = false; rt.connecting = true;
  press(KEY_F2);
  shot("verbinden");
  check(actBusy(), "druk bewaard tijdens verbinden");
  online = true; run(50);
  check(lastHas("light.eettafel"), "alsnog verstuurd");
  online = wifi = false; rt.connecting = false;
  press(KEY_OK);
  run(15200);
  shot("geen_wifi");
  check(!actBusy(), "opgegeven na 15 s");
  online = wifi = true;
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
  printf("%d controles, %d fout, %d schermen\n", checks, fails, shots);
  return fails;
}
