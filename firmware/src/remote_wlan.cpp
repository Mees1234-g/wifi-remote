#include "remote_wlan.h"
#include "remote_actions.h"
#include "remote_options.h"
#include "remote_settings.h"
#include "remote_shelly.h"
#include "remote_sleep.h"
#include <WiFi.h>
#include <DNSServer.h>
#include <ESPmDNS.h>

static DNSServer dns;
static String apSsid;
static bool apActive = false;
static bool mdnsStarted = false;
static bool wasConnected = false;
static bool fastTry = false;       // bezig met één bekend access point
static uint32_t tryStarted = 0;

// Zonder thuiswifi: het netwerk van een Shelly.
static String shellySsid;                    // leeg = we gebruiken de thuiswifi
static uint32_t homeSince = 0;               // sinds wanneer we de thuiswifi zoeken
static bool homeMissing = false;
static uint32_t lastJoin = 0;
RTC_DATA_ATTR static bool missingBefore = false;
RTC_DATA_ATTR static uint8_t wakes = 0;
static const uint32_t HOME_WAIT_MS = 5000;   // zo lang zoeken voordat we een andere weg kiezen
static const uint32_t JOIN_MS = 7000;
static const uint32_t HOME_AGAIN_MS = 300000;

static const uint32_t FAST_TRY_MS = 2500;    // daarna alle access points zoeken
static const uint32_t FULL_TRY_MS = 15000;   // daarna opnieuw beginnen

// Zoekt alle access points met deze naam en kiest het sterkste.
static void connectBest() {
  if (shellySsid.length() || !homeSince) homeSince = max<uint32_t>(1, millis());
  shellySsid = "";
  fastTry = false;
  tryStarted = millis();
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
  WiFi.begin(settings.wifiSsid.c_str(), settings.wifiPass.c_str());
  Serial.printf("Verbinden met \"%s\" (sterkste access point)...\n", settings.wifiSsid.c_str());
}

static void joinShelly(const char *ssid, const char *pass) {
  fastTry = false;
  shellySsid = ssid;
  tryStarted = millis();
  WiFi.disconnect();
  WiFi.begin(ssid, pass);
  Serial.printf("Geen thuiswifi: verbinden met Shelly \"%s\"...\n", ssid);
}

// Is de thuiswifi er niet, kies dan het netwerk van een Shelly.
static void withoutHome(uint32_t now, bool conn) {
  if (conn && !shellySsid.length()) {
    homeMissing = missingBefore = false;
    homeSince = 0;
    return;
  }
  if (!homeMissing && homeSince && now - homeSince > HOME_WAIT_MS) homeMissing = missingBefore = true;
  if (!homeMissing || !options.shellyNet || !options.shelly || apActive) return;
  bool on = shellySsid.length();
  if (on && conn && now - tryStarted > HOME_AGAIN_MS && sleepIdleMs() > 10000) {   // af en toe kijken of thuis er weer is
    homeMissing = false;
    homeSince = 0;
    WiFi.disconnect();
    connectBest();
    return;
  }
  if (on && !conn) {
    if (now - tryStarted < JOIN_MS) return;
    homeSince = 0;                              // lukt niet: thuiswifi weer een kans geven
    WiFi.disconnect();
    connectBest();
    return;
  }
  char ssid[33], pass[65];
  bool asked = actWantsNet(ssid, pass);
  if (!asked && (on || !shellyMainNet(ssid, pass))) return;
  if (on && shellySsid == ssid) return;
  if (!on && lastJoin && now - homeSince < HOME_WAIT_MS) return;
  lastJoin = now;
  joinShelly(ssid, pass);
}

static void startAp() {
  if (apActive) return;
  WiFi.mode(WIFI_AP_STA);                // AP+STA: dan kan de webpagina ook naar netwerken zoeken
  settingsEnsureCode();
  WiFi.softAP(apSsid.c_str(), settings.code.c_str());
  delay(100);
  dns.start(53, "*", WiFi.softAPIP());   // elke domeinnaam -> deze pagina (captive portal)
  apActive = true;
  Serial.printf("Instelnetwerk aan: \"%s\", ga naar http://%s\n", apSsid.c_str(), WiFi.softAPIP().toString().c_str());
}

void wlanBegin(bool fromSleep) {
  String id = deviceId();
  apSsid = "Afstandsbed-";
  for (const char *c = id.c_str() + id.length() - 4; *c; c++) apSsid += (char)toupper(*c);

  WiFi.persistent(false);
  WiFi.setHostname(hostName().c_str());
  if (!settingsHasWifi()) {
    startAp();
    return;
  }
  WiFi.mode(WIFI_STA);
  settingsEnsureCode();
  WiFi.setAutoReconnect(true);
  // Vorige keer geen thuiswifi? Dan meteen de andere weg, en elke achtste keer eerst weer thuis proberen.
  lastJoin = 0;
  homeMissing = fromSleep && missingBefore && (++wakes % 8 || !options.shellyNet);
  if (fromSleep && sleepHasCache() && rtcCache.wifiChannel > 0) {
    fastTry = true;
    tryStarted = millis();
    homeSince = max<uint32_t>(1, millis());
    WiFi.begin(settings.wifiSsid.c_str(), settings.wifiPass.c_str(), rtcCache.wifiChannel, rtcCache.wifiBssid, true);
    Serial.printf("Snel verbinden (kanaal %d)...\n", rtcCache.wifiChannel);
  } else connectBest();
}

void wlanStartSetup() { startAp(); }

void wlanStopSetup() {
  if (!apActive) return;
  dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  apActive = false;
  Serial.println("Instelnetwerk uit");
}

void wlanLoop() {
  uint32_t now = millis();
  if (apActive) dns.processNextRequest();

  bool conn = WiFi.status() == WL_CONNECTED;
  if (conn && !wasConnected) {
    fastTry = false;
    Serial.printf("Wifi verbonden: IP %s, %d dBm\n", WiFi.localIP().toString().c_str(), WiFi.RSSI());
    if (!shellySsid.length()) sleepSaveWifi();
    if (!mdnsStarted && MDNS.begin(hostName().c_str())) {
      MDNS.addService("http", "tcp", 80);
      mdnsStarted = true;
    }
  } else if (!conn && wasConnected) {
    // Verbinding kwijt (bv. naar een andere kamer gelopen): opnieuw het sterkste zoeken.
    Serial.println("Wifi-verbinding verbroken");
    tryStarted = now;
    if (!shellySsid.length()) homeSince = now;
  }
  wasConnected = conn;
  withoutHome(now, conn);
  if (shellySsid.length()) return;

  // Niet zoeken terwijl iemand op het instelnetwerk zit: de radio verspringt dan van kanaal.
  if (conn || !settingsHasWifi() || (apActive && WiFi.softAPgetStationNum())) return;
  if (now - tryStarted < (fastTry ? FAST_TRY_MS : FULL_TRY_MS)) return;
  sleepForgetWifi();
  WiFi.disconnect();
  connectBest();
}

bool wlanConnected() { return WiFi.status() == WL_CONNECTED; }
bool wlanHome() { return wlanConnected() && !shellySsid.length(); }
bool wlanHomeMissing() { return homeMissing; }
String wlanNet() { return wlanConnected() ? shellySsid : String(); }
bool wlanApActive() { return apActive; }
uint8_t wlanApClients() { return apActive ? WiFi.softAPgetStationNum() : 0; }
String wlanApSsid() { return apSsid; }
String wlanApIp() { return WiFi.softAPIP().toString(); }
String wlanIp() { return wlanConnected() ? WiFi.localIP().toString() : String(); }
String wlanSsid() { return shellySsid.length() ? shellySsid : settings.wifiSsid; }
int wlanRssi() { return wlanConnected() ? WiFi.RSSI() : 0; }
