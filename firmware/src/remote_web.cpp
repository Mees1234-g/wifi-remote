#include "remote_web.h"
#include "remote_page.h"
#include "remote_settings.h"
#include "remote_state.h"
#include "remote_version.h"
#include "remote_wlan.h"
#include "remote_ha.h"
#include "remote_hw.h"
#include "remote_devices.h"
#include "remote_actions.h"
#include "remote_sleep.h"
#include "remote_ui.h"
#include <WiFi.h>
#include <WebServer.h>
#include <HTTPUpdateServer.h>
#include <ArduinoJson.h>
#include <algorithm>
#include <vector>

static WebServer server(80);
static HTTPUpdateServer updater;
static uint32_t restartAt = 0;

bool webRestartPending() { return restartAt != 0; }

static void sendJson(JsonDocument &doc) {
  String out;
  serializeJson(doc, out);
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", out);
}

// Op je thuisnetwerk vraagt de pagina om de webcode (te zien bij Instellingen op het scherm).
// Wie op het instelnetwerk zit, heeft die code al gebruikt om te verbinden.
static bool allowed() {
  if (wlanApActive() && server.client().localIP() == WiFi.softAPIP()) return true;
  if (settings.code.length() && server.authenticate("admin", settings.code.c_str())) return true;
  server.requestAuthentication(DIGEST_AUTH, "Wifi-afstandsbediening", "Code nodig: kijk op het scherm bij Instellingen (F3 + F4).");
  return false;
}

// Opdrachten alleen van onze eigen pagina: een andere website kan deze kop niet meesturen.
static bool allowedPost() {
  if (!allowed()) return false;
  if (server.header("X-Remote") == "1") {
    sleepResetIdle();
    return true;
  }
  server.send(403, "text/plain", "Niet toegestaan");
  return false;
}

static void handleRoot() {
  if (!allowed()) return;
  sleepResetIdle();
  server.sendHeader("Cache-Control", "no-store");
  server.send_P(200, "text/html; charset=utf-8", PAGE_HTML);
}

static void handleStatus() {
  if (!allowed()) return;
  if (server.arg("active") == "1") sleepResetIdle();   // iemand is met de pagina bezig
  JsonDocument doc;
  doc["id"] = deviceId();
  doc["fw"] = FW_VERSION;
  doc["name"] = settings.name;
  JsonObject w = doc["wifi"].to<JsonObject>();
  w["connected"] = wlanConnected();
  w["ssid"] = wlanSsid();
  w["ip"] = wlanIp();
  w["rssi"] = wlanRssi();
  w["host"] = wlanConnected() ? hostName() : String();
  JsonObject ap = doc["ap"].to<JsonObject>();
  ap["active"] = wlanApActive();
  ap["ssid"] = wlanApSsid();
  JsonObject m = doc["mqtt"].to<JsonObject>();
  m["connected"] = haConnected();
  m["text"] = haStatusText();
  m["topic"] = haBaseTopic();
  JsonObject b = doc["battery"].to<JsonObject>();
  b["v"] = rt.vbat;
  b["pct"] = rt.batPct;
  doc["lastKey"] = rt.lastKey;
  doc["uptime"] = millis() / 1000;
  sendJson(doc);
}

// Wachtwoorden gaan nooit terug naar de browser; alleen of er een is opgeslagen.
static void handleConfig() {
  if (!allowed()) return;
  JsonDocument doc;
  doc["ssid"] = settings.wifiSsid;
  doc["hasPass"] = settings.wifiPass.length() > 0;
  doc["mhost"] = settings.mqttHost;
  doc["mport"] = settings.mqttPort;
  doc["muser"] = settings.mqttUser;
  doc["hasMpass"] = settings.mqttPass.length() > 0;
  doc["name"] = settings.name;
  sendJson(doc);
}

static void handleScan() {
  if (!allowed()) return;
  sleepResetIdle();
  int n = WiFi.scanNetworks();   // duurt 2 à 3 seconden
  JsonDocument doc;
  JsonArray arr = doc.to<JsonArray>();
  // Sorteren op signaalsterkte en dubbele namen (meerdere access points) overslaan.
  std::vector<int> idx;
  for (int i = 0; i < n; i++) idx.push_back(i);
  std::sort(idx.begin(), idx.end(), [](int a, int b) { return WiFi.RSSI(a) > WiFi.RSSI(b); });
  std::vector<String> seen;
  for (int i : idx) {
    String ssid = WiFi.SSID(i);
    if (ssid.isEmpty()) continue;   // verborgen netwerk
    if (std::find(seen.begin(), seen.end(), ssid) != seen.end()) continue;
    seen.push_back(ssid);
    JsonObject o = arr.add<JsonObject>();
    o["ssid"] = ssid;
    o["rssi"] = WiFi.RSSI(i);
    o["secure"] = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
    if (seen.size() >= 25) break;
  }
  WiFi.scanDelete();
  sendJson(doc);
}

static void handleSave() {
  if (!allowedPost()) return;
  String ssid = server.arg("ssid");
  ssid.trim();
  if (ssid.isEmpty()) {
    server.send(400, "text/plain", "netwerknaam ontbreekt");
    return;
  }
  String pass = server.arg("pass");
  String host = server.arg("mhost");
  host.trim();
  String mpass = server.arg("mpass");
  // Ander brokeradres? Dan nooit stilletjes het oude wachtwoord daarheen sturen.
  if (host.length() && host != settings.mqttHost && settings.mqttPass.length() && !mpass.length()) {
    server.send(400, "text/plain", "Je hebt een ander brokeradres ingevuld. Vul ook het MQTT-wachtwoord opnieuw in.");
    return;
  }
  // Leeg wachtwoord = oude houden, behalve als je een ander netwerk kiest (dan: open netwerk).
  if (ssid != settings.wifiSsid || pass.length()) settings.wifiPass = pass;
  settings.wifiSsid = ssid;

  settings.mqttHost = host;
  long port = server.arg("mport").toInt();
  settings.mqttPort = (port > 0 && port < 65536) ? port : 1883;
  String user = server.arg("muser");
  user.trim();
  settings.mqttUser = user;
  if (mpass.length()) settings.mqttPass = mpass;
  if (host.isEmpty()) settings.mqttPass = "";

  String name = server.arg("name");
  name.trim();
  if (name.length()) settings.name = name.substring(0, 40);

  settingsSave();
  Serial.println("Instellingen opgeslagen, herstarten...");
  JsonDocument doc;
  doc["ok"] = true;
  sendJson(doc);
  restartAt = millis() + 1000;
}

static void handleReset() {
  if (!allowedPost()) return;
  settingsClear();
  devicesClearNvs();
  Serial.println("Fabrieksinstellingen, herstarten...");
  server.send(200, "application/json", "{\"ok\":true}");
  restartAt = millis() + 1000;
}

// ── Fase 2/3: apparaat-/favoriet-instellingen ──

static void handleEntitiesGet() {
  if (!allowed()) return;
  JsonDocument doc;
  JsonArray arr = doc["entities"].to<JsonArray>();
  for (uint8_t i = 0; i < deviceCount; i++) {
    JsonObject o = arr.add<JsonObject>();
    o["id"] = devices[i].entityId;
    o["name"] = devices[i].name;
  }
  JsonArray fav = doc["favorites"].to<JsonArray>();
  for (uint8_t i = 0; i < MAX_FAVORITES; i++) fav.add(favorites[i]);
  sendJson(doc);
}

static void handleEntitiesSave() {
  if (!allowedPost()) return;
  if (!devicesApplyConfig(server.arg("plain").c_str())) {
    server.send(400, "text/plain", "Controleer de lijst: alleen light. en switch., geen dubbele, maximaal 8.");
    return;
  }
  actReset();
  uiDevicesChanged();
  haPublishConfig();
  JsonDocument r;
  r["ok"] = true;
  r["count"] = deviceCount;
  sendJson(r);
}

// Captive portal: in het setup-netwerk stuurt elke onbekende pagina je naar de instellingen,
// zodat telefoons en laptops vanzelf de pagina openen.
static void handleNotFound() {
  if (wlanApActive()) {
    String host = server.hostHeader();
    String apIp = wlanApIp();
    if (host != apIp && host != wlanIp() && !host.startsWith(hostName())) {
      server.sendHeader("Location", "http://" + apIp + "/", true);
      server.send(302, "text/plain", "");
      return;
    }
  }
  server.send(404, "text/plain", "Niet gevonden");
}

void webBegin() {
  server.on("/", HTTP_GET, handleRoot);
  server.on("/api/status", HTTP_GET, handleStatus);
  server.on("/api/config", HTTP_GET, handleConfig);
  server.on("/api/scan", HTTP_GET, handleScan);
  server.on("/api/save", HTTP_POST, handleSave);
  server.on("/api/reset", HTTP_POST, handleReset);
  server.on("/api/entities", HTTP_GET, handleEntitiesGet);
  server.on("/api/entities", HTTP_POST, handleEntitiesSave);
  updater.setup(&server, "/update", "admin", settings.code);   // firmware-update via de browser
  server.collectAllHeaders();                                 // nodig voor X-Remote en Origin
  server.onNotFound(handleNotFound);
  server.begin();
  Serial.println("Webserver gestart op poort 80");
}

void webLoop() {
  server.handleClient();
  if (restartAt && (int32_t)(millis() - restartAt) >= 0) {
    delay(100);
    ESP.restart();
  }
}
