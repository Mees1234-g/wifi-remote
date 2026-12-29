// Kiest hij het goede netwerk? Echte remote_wlan.cpp met een nagebootste radio.
#include <WiFi.h>
#include <ESPmDNS.h>
#include "remote_actions.h"
#include "remote_options.h"
#include "remote_settings.h"
#include "remote_shelly.h"
#include "remote_sleep.h"
#include "remote_wlan.h"
uint32_t fakeMillis = 1000;
FakeWifi WiFi; FakeSerial Serial; FakeMdns MDNS;
Settings settings; Options options = {}; RtcCache rtcCache = {};
static std::string wants;
static uint32_t idle = 0;
static int checks = 0, fails = 0;
bool settingsHasWifi() { return true; }
void settingsEnsureCode() {}
String deviceId() { return "wifiremote_a1b2c3"; }
String hostName() { return "x"; }
bool sleepHasCache() { return false; }
void sleepSaveWifi() {} void sleepForgetWifi() {}
uint32_t sleepIdleMs() { return idle; }
bool actWantsNet(char *s, char *p) { strcpy(p, "geheim12"); strcpy(s, wants.c_str()); return !wants.empty(); }
bool shellyMainNet(char *s, char *p) { strcpy(p, "geheim12"); strcpy(s, "Pro3"); return true; }
static void run(uint32_t ms) { for (uint32_t t = 0; t < ms; t += 20) { fakeMillis += 20; wlanLoop(); } }
static void check(bool ok, const char *w) { checks++; if (!ok) { fails++; printf("FOUT: %s (net %s)\n", w, WiFi.ssid.c_str()); } }
int main() {
  settings.wifiSsid = "Thuis";
  options.shelly = options.shellyNet = true;
  WiFi.there = {"Thuis", "Pro3", "Plus"};
  wlanBegin(false); run(2000);
  check(wlanHome() && !wlanHomeMissing() && wlanNet().empty(), "thuiswifi gaat voor");
  WiFi.there.erase("Thuis"); run(3000);
  check(!wlanConnected() && !wlanHomeMissing(), "even weg: nog niet overstappen");
  run(5000);
  check(wlanHomeMissing() && wlanConnected() && !wlanHome() && wlanNet() == "Pro3", "daarna het netwerk van de hoofd-Shelly");
  wants = "Plus"; run(2000);
  check(wlanNet() == "Plus", "andere lamp: het netwerk van die Shelly");
  wants = ""; run(2000);
  check(wlanNet() == "Plus", "daarna niet onnodig wisselen");
  int b = WiFi.begins; run(60000);
  check(WiFi.begins == b, "blijft rustig verbonden");
  // opnieuw wakker, thuiswifi nog steeds weg
  WiFi.ssid = ""; wlanBegin(true); run(1600);
  check(wlanNet() == "Pro3", "na het slapen meteen naar het Shelly-netwerk");
  WiFi.there.insert("Thuis"); idle = 20000; run(310000);
  check(wlanHome() && !wlanHomeMissing(), "thuiswifi terug: vanzelf weer daarheen");
  // niets bereikbaar
  WiFi.there.clear(); idle = 0; run(30000);
  check(!wlanConnected() && wlanHomeMissing(), "niets te vinden");
  WiFi.there = {"Thuis"}; run(12000);
  check(wlanHome(), "blijft thuis proberen als de Shelly er ook niet is");
  // keuze uit: nooit naar een ander netwerk
  options.shellyNet = false; WiFi.there = {"Pro3"}; run(40000);
  check(!wlanConnected() && WiFi.ssid == "Thuis" && wlanHomeMissing(), "keuze uit: alleen thuiswifi");
  printf("%d controles van de wifi-keuze, %d fout\n", checks, fails);
  return fails;
}
