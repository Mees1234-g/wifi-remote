#include "remote_wlan.h"
#include "remote_settings.h"
#include "remote_sleep.h"
#include <WiFi.h>
#include <DNSServer.h>
#include <ESPmDNS.h>

static DNSServer dns;
static String apSsid;
static bool apActive = false;
static bool apForced = false;      // via F1+F2 aangezet (niet vanzelf weer uit zolang er iemand op zit)
static bool mdnsStarted = false;
static bool wasConnected = false;
static uint32_t lastOk = 0;        // laatste moment dat wifi verbonden was (of start)
static uint32_t connectedAt = 0;
static uint32_t apStartedAt = 0;
static uint32_t lastRetry = 0;

static const uint32_t FAIL_TO_AP_MS   = 30000;    // na 30 s zonder wifi: setup-netwerk aan
static const uint32_t AP_OFF_AFTER_MS = 30000;    // na 30 s verbonden: automatisch setup-netwerk weer uit
static const uint32_t FORCED_AP_MS    = 600000;   // handmatig setup-netwerk: max 10 min
static const uint32_t RETRY_MS        = 120000;   // in setup-modus elke 2 min opnieuw proberen te verbinden

static void startAp(bool forced) {
  if (apActive) {
    apForced |= forced;
    return;
  }
  // Altijd AP+STA: dan kan de webpagina ook naar netwerken zoeken.
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(apSsid.c_str());
  delay(100);
  dns.start(53, "*", WiFi.softAPIP());   // elke domeinnaam -> deze pagina (captive portal)
  apActive = true;
  apForced = forced;
  apStartedAt = millis();
  Serial.printf("Setup-netwerk aan: \"%s\", ga naar http://%s\n", apSsid.c_str(), WiFi.softAPIP().toString().c_str());
}

static void stopAp() {
  dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  apActive = false;
  apForced = false;
  Serial.println("Setup-netwerk uit");
}

static void initApSsid() {
  String id = deviceId();
  String tail = id.substring(id.length() - 4);
  tail.toUpperCase();
  apSsid = "Afstandsbed-" + tail;
}

void wlanBegin() {
  initApSsid();
  WiFi.persistent(false);
  WiFi.setHostname(hostName().c_str());
  lastOk = millis();

  if (settingsHasWifi()) {
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin(settings.wifiSsid.c_str(), settings.wifiPass.c_str());
    Serial.printf("Verbinden met \"%s\"...\n", settings.wifiSsid.c_str());
  } else {
    Serial.println("Nog geen wifi ingesteld");
    startAp(false);
  }
}

void wlanBeginFast() {
  initApSsid();
  WiFi.persistent(false);
  WiFi.setHostname(hostName().c_str());
  lastOk = millis();

  if (!settingsHasWifi()) {
    startAp(false);
    return;
  }

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);

  // Snelle herverbinding: gebruik het opgeslagen kanaal en BSSID
  if (sleepHasCache() && rtcCache.wifiChannel > 0) {
    Serial.printf("Snel verbinden met \"%s\" (kanaal %d)...\n",
                  settings.wifiSsid.c_str(), rtcCache.wifiChannel);
    WiFi.begin(settings.wifiSsid.c_str(), settings.wifiPass.c_str(),
               rtcCache.wifiChannel, rtcCache.wifiBssid, true);
  } else {
    Serial.printf("Verbinden met \"%s\"...\n", settings.wifiSsid.c_str());
    WiFi.begin(settings.wifiSsid.c_str(), settings.wifiPass.c_str());
  }
}

void wlanStartSetup() { startAp(true); }

void wlanLoop() {
  uint32_t now = millis();
  if (apActive) dns.processNextRequest();

  bool conn = WiFi.status() == WL_CONNECTED;
  if (conn) {
    lastOk = now;
    if (!wasConnected) {
      connectedAt = now;
      WiFi.setAutoReconnect(true);
      Serial.printf("Wifi verbonden: %s, IP %s, %d dBm\n", WiFi.SSID().c_str(),
                    WiFi.localIP().toString().c_str(), WiFi.RSSI());
      // BSSID en kanaal opslaan voor snelle herverbinding na deep sleep
      sleepSaveWifi();
      if (!mdnsStarted && MDNS.begin(hostName().c_str())) {
        MDNS.addService("http", "tcp", 80);
        mdnsStarted = true;
        Serial.printf("Bereikbaar op http://%s.local\n", hostName().c_str());
      }
    }
  } else if (wasConnected) {
    Serial.println("Wifi-verbinding verbroken");
  }
  wasConnected = conn;

  // Lukt verbinden niet: setup-netwerk aanzetten. Stop dan de automatische
  // pogingen, anders springt de radio steeds van kanaal en valt het setup-netwerk weg.
  if (settingsHasWifi() && !conn && !apActive && now - lastOk > FAIL_TO_AP_MS) {
    Serial.println("Kan niet verbinden met wifi");
    WiFi.setAutoReconnect(false);
    WiFi.disconnect();
    startAp(false);
    lastRetry = now;
  }

  if (apActive) {
    bool someoneOnAp = WiFi.softAPgetStationNum() > 0;
    // Af en toe opnieuw proberen (bv. router stond even uit), maar niet als iemand de setuppagina gebruikt.
    if (settingsHasWifi() && !conn && !someoneOnAp && now - lastRetry > RETRY_MS) {
      lastRetry = now;
      WiFi.begin(settings.wifiSsid.c_str(), settings.wifiPass.c_str());
    }
    if (conn && !someoneOnAp) {
      if (!apForced && now - connectedAt > AP_OFF_AFTER_MS) stopAp();
      else if (apForced && now - apStartedAt > FORCED_AP_MS) stopAp();
    }
  }
}

bool wlanConnected() { return WiFi.status() == WL_CONNECTED; }
bool wlanApActive() { return apActive; }
String wlanApSsid() { return apSsid; }
String wlanApIp() { return WiFi.softAPIP().toString(); }
String wlanIp() { return wlanConnected() ? WiFi.localIP().toString() : String(); }
String wlanSsid() { return settings.wifiSsid; }
int wlanRssi() { return wlanConnected() ? WiFi.RSSI() : 0; }
