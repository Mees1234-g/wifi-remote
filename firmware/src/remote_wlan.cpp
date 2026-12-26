#include "remote_wlan.h"
#include "remote_settings.h"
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

static const uint32_t FAST_TRY_MS = 2500;    // daarna alle access points zoeken
static const uint32_t FULL_TRY_MS = 15000;   // daarna opnieuw beginnen

// Zoekt alle access points met deze naam en kiest het sterkste.
static void connectBest() {
  fastTry = false;
  tryStarted = millis();
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
  WiFi.begin(settings.wifiSsid.c_str(), settings.wifiPass.c_str());
  Serial.printf("Verbinden met \"%s\" (sterkste access point)...\n", settings.wifiSsid.c_str());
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
  String tail = id.substring(id.length() - 4);
  tail.toUpperCase();
  apSsid = "Afstandsbed-" + tail;

  WiFi.persistent(false);
  WiFi.setHostname(hostName().c_str());
  if (!settingsHasWifi()) {
    startAp();
    return;
  }
  WiFi.mode(WIFI_STA);
  settingsEnsureCode();
  WiFi.setAutoReconnect(true);
  if (fromSleep && sleepHasCache() && rtcCache.wifiChannel > 0) {
    fastTry = true;
    tryStarted = millis();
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
    sleepSaveWifi();
    if (!mdnsStarted && MDNS.begin(hostName().c_str())) {
      MDNS.addService("http", "tcp", 80);
      mdnsStarted = true;
    }
  } else if (!conn && wasConnected) {
    // Verbinding kwijt (bv. naar een andere kamer gelopen): opnieuw het sterkste zoeken.
    Serial.println("Wifi-verbinding verbroken");
    tryStarted = now;
  }
  wasConnected = conn;

  // Niet zoeken terwijl iemand op het instelnetwerk zit: de radio verspringt dan van kanaal.
  if (conn || !settingsHasWifi() || (apActive && WiFi.softAPgetStationNum())) return;
  if (now - tryStarted < (fastTry ? FAST_TRY_MS : FULL_TRY_MS)) return;
  sleepForgetWifi();
  WiFi.disconnect();
  connectBest();
}

bool wlanConnected() { return WiFi.status() == WL_CONNECTED; }
bool wlanApActive() { return apActive; }
uint8_t wlanApClients() { return apActive ? WiFi.softAPgetStationNum() : 0; }
String wlanApSsid() { return apSsid; }
String wlanApIp() { return WiFi.softAPIP().toString(); }
String wlanIp() { return wlanConnected() ? WiFi.localIP().toString() : String(); }
String wlanSsid() { return settings.wifiSsid; }
int wlanRssi() { return wlanConnected() ? WiFi.RSSI() : 0; }
