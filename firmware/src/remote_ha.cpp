#include "remote_ha.h"
#include "remote_settings.h"
#include "remote_state.h"
#include "remote_version.h"
#include "remote_wlan.h"
#include "remote_sleep.h"
#include "remote_devices.h"
#include <WiFi.h>
#include <ESPmDNS.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>

static WiFiClient net;
static PubSubClient mqtt(net);
static String base;            // wifiremote/<id>
static String availTopic;      // wifiremote/<id>/status
static IPAddress resolvedIp;
static uint32_t lastTry = 0;
static uint32_t retryMs = 5000;
static bool discoveryPending = false;
static int lastRc = 0;

static const char *DISCOVERY = "homeassistant";

String haBaseTopic() { return base; }
bool haConnected() { return mqtt.connected(); }

String haStatusText() {
  if (!settingsHasMqtt()) return "niet ingesteld";
  if (!wlanConnected()) return "wacht op wifi";
  if (mqtt.connected()) return "verbonden";
  if (lastTry == 0) return "verbinden...";
  int rc = lastRc ? lastRc : mqtt.state();
  switch (rc) {
    case 4:
    case 5: return "inlog geweigerd";
    case -2: return "broker onbereikbaar";
    case -4: return "geen antwoord";
    case -3: return "verbinding verbroken";
    default: return "fout (rc=" + String(rc) + ")";
  }
}

// Gemeenschappelijk "device"-blok: zo groepeert HA alle entiteiten onder één apparaat.
static void addDevice(JsonDocument &doc) {
  JsonObject dev = doc["device"].to<JsonObject>();
  dev["identifiers"].to<JsonArray>().add(deviceId());
  dev["name"] = settings.name;
  dev["manufacturer"] = "DIY";
  dev["model"] = "Wifi-afstandsbediening (XIAO ESP32-S3)";
  dev["sw_version"] = FW_VERSION;
  if (wlanConnected()) dev["configuration_url"] = "http://" + wlanIp() + "/";
}

static void publishJson(const String &topic, JsonDocument &doc, bool retain) {
  String payload;
  serializeJson(doc, payload);
  if (!mqtt.publish(topic.c_str(), payload.c_str(), retain)) {
    Serial.printf("MQTT publish mislukt: %s (%u bytes)\n", topic.c_str(), payload.length());
  }
}

static void publishSensor(const char *obj, const char *name, const char *tmpl, const char *devClass,
                          const char *unit, bool diagnostic, const char *icon = nullptr) {
  JsonDocument doc;
  String id = deviceId();
  doc["name"] = name;
  doc["unique_id"] = id + "_" + obj;
  doc["state_topic"] = base + "/state";
  doc["value_template"] = tmpl;
  if (devClass) doc["device_class"] = devClass;
  if (unit) {
    doc["unit_of_measurement"] = unit;
    doc["state_class"] = "measurement";
  }
  if (diagnostic) doc["entity_category"] = "diagnostic";
  if (icon) doc["icon"] = icon;
  doc["availability_topic"] = availTopic;
  addDevice(doc);
  publishJson(String(DISCOVERY) + "/sensor/" + id + "/" + obj + "/config", doc, true);
}

static void publishDiscovery() {
  String id = deviceId();

  for (uint8_t k = 0; k < KEY_COUNT; k++) {
    // 1) Event-entiteit per knop: zichtbaar op de apparaatpagina en in het logboek.
    JsonDocument ev;
    ev["name"] = keyName(k);
    ev["unique_id"] = id + "_btn_" + keyId(k);
    ev["state_topic"] = base + "/event/" + keyId(k);
    JsonArray types = ev["event_types"].to<JsonArray>();
    types.add("press");
    types.add("long_press");
    ev["device_class"] = "button";
    ev["availability_topic"] = availTopic;
    addDevice(ev);
    publishJson(String(DISCOVERY) + "/event/" + id + "/" + keyId(k) + "/config", ev, true);

    // 2) Apparaat-triggers (kort en lang): handig in de automatisering-editor.
    for (int l = 0; l < 2; l++) {
      JsonDocument tr;
      tr["automation_type"] = "trigger";
      tr["topic"] = base + "/action";
      tr["payload"] = String(keyId(k)) + (l ? "_long" : "_short");
      tr["type"] = l ? "button_long_press" : "button_short_press";
      tr["subtype"] = keyName(k);
      addDevice(tr);
      publishJson(String(DISCOVERY) + "/device_automation/" + id + "/" + keyId(k) + (l ? "_long" : "_short") + "/config",
                  tr, true);
    }
  }

  publishSensor("battery", "Accu", "{{ value_json.battery }}", "battery", "%", false);
  publishSensor("battery_v", "Accuspanning", "{{ value_json.battery_v }}", "voltage", "V", true);
  publishSensor("rssi", "Wifi-signaal", "{{ value_json.rssi }}", "signal_strength", "dBm", true);
  publishSensor("ip", "IP-adres", "{{ value_json.ip }}", nullptr, nullptr, true, "mdi:ip-network");
  Serial.println("Home Assistant discovery verstuurd");
}

void haPublishState() {
  if (!mqtt.connected()) return;
  JsonDocument doc;
  doc["battery"] = rt.batPct;
  doc["battery_v"] = serialized(String(rt.vbat, 2));
  doc["rssi"] = wlanRssi();
  doc["ip"] = wlanIp();
  publishJson(base + "/state", doc, true);
}

void haPublishKey(uint8_t key, Press type) {
  if (!mqtt.connected()) return;
  bool lng = type == Press::Long;
  String action = String(keyId(key)) + (lng ? "_long" : "_short");
  mqtt.publish((base + "/action").c_str(), action.c_str(), false);

  JsonDocument doc;
  doc["event_type"] = lng ? "long_press" : "press";
  publishJson(base + "/event/" + keyId(key), doc, false);
}

void haDisconnect() {
  if (!mqtt.connected()) return;
  // Status naar "sleeping" zodat HA weet dat we slapen (niet offline/kapot)
  mqtt.publish(availTopic.c_str(), "online", true);  // blijf "online" - we komen snel terug
  haPublishState();
  mqtt.disconnect();
  Serial.println("MQTT: netjes afgesloten voor sleep");
}

static void onMessage(char *topic, uint8_t *payload, unsigned int len) {
  // Home Assistant herstart -> discovery opnieuw sturen
  if (strcmp(topic, "homeassistant/status") == 0 && len == 6 && memcmp(payload, "online", 6) == 0) {
    discoveryPending = true;
    return;
  }
  // Null-terminate het bericht voor JSON-parsing
  char *msg = (char *)malloc(len + 1);
  if (!msg) return;
  memcpy(msg, payload, len);
  msg[len] = '\0';

  String t(topic);
  if (t == base + "/devices")       devicesParseStates(msg);
  else if (t == base + "/config/set") {
    if (devicesApplyConfig(msg)) haPublishConfig();
  }
  else if (t == base + "/info/energy")  energyParse(msg);
  else if (t == base + "/info/climate") climateParse(msg);
  else if (t == base + "/info/media")   mediaParse(msg);
  else if (t == base + "/notify")       notifyParse(msg);
  free(msg);
}

static bool tryConnect() {
  String host = settings.mqttHost;
  // ESP32 lost ".local"-namen niet vanzelf op; dat doen we via mDNS.
  if (host.endsWith(".local")) {
    IPAddress ip = MDNS.queryHost(host.substring(0, host.length() - 6), 2000);
    if (ip == IPAddress()) {
      Serial.printf("MQTT: kan %s niet vinden via mDNS\n", host.c_str());
      lastRc = -2;
      return false;
    }
    resolvedIp = ip;
    mqtt.setServer(resolvedIp, settings.mqttPort);
  } else {
    mqtt.setServer(settings.mqttHost.c_str(), settings.mqttPort);
  }

  String id = deviceId();
  const char *user = settings.mqttUser.length() ? settings.mqttUser.c_str() : nullptr;
  const char *pass = settings.mqttPass.length() ? settings.mqttPass.c_str() : nullptr;
  Serial.printf("MQTT: verbinden met %s:%u...\n", settings.mqttHost.c_str(), settings.mqttPort);
  bool ok = mqtt.connect(id.c_str(), user, pass, availTopic.c_str(), 1, true, "offline");
  lastRc = mqtt.state();
  if (!ok) {
    Serial.printf("MQTT: mislukt, %s\n", haStatusText().c_str());
    return false;
  }
  lastRc = 0;
  Serial.println("MQTT: verbonden");
  mqtt.publish(availTopic.c_str(), "online", true);
  mqtt.subscribe("homeassistant/status");
  // Fase 2/3: abonneer op apparaat- en info-topics
  mqtt.subscribe((base + "/devices").c_str());
  mqtt.subscribe((base + "/config/set").c_str());
  mqtt.subscribe((base + "/info/energy").c_str());
  mqtt.subscribe((base + "/info/climate").c_str());
  mqtt.subscribe((base + "/info/media").c_str());
  mqtt.subscribe((base + "/notify").c_str());
  publishDiscovery();
  haPublishState();
  haPublishConfig();
  // Status opslaan in RTC-cache
  sleepSaveHa("verbonden", true);
  return true;
}

void haBegin() {
  base = "wifiremote/" + deviceId();
  availTopic = base + "/status";
  mqtt.setBufferSize(1536);   // discovery-berichten zijn groter dan de standaard 256 bytes
  mqtt.setKeepAlive(30);
  mqtt.setSocketTimeout(5);
  mqtt.setCallback(onMessage);
  net.setConnectionTimeout(3000);   // max 3 s blokkeren als de broker niet antwoordt
}

// ── Fase 2/3: commando's publiceren ──

void haPublishCmd(const char *action, const char *entityId) {
  if (!mqtt.connected()) return;
  JsonDocument doc;
  doc["action"] = action;
  doc["entity_id"] = entityId;
  publishJson(base + "/cmd", doc, false);
}

void haPublishBrightness(const char *entityId, uint8_t percent) {
  if (!mqtt.connected()) return;
  JsonDocument doc;
  doc["action"] = "brightness";
  doc["entity_id"] = entityId;
  doc["percent"] = percent;
  publishJson(base + "/cmd", doc, false);
}

void haPublishTimerIn(const char *entityId, uint16_t minutes) {
  if (!mqtt.connected()) return;
  JsonDocument doc;
  doc["action"] = "timer_off_in";
  doc["entity_id"] = entityId;
  doc["minutes"] = minutes;
  publishJson(base + "/cmd", doc, false);
}

void haPublishTimerAt(const char *entityId, const char *time) {
  if (!mqtt.connected()) return;
  JsonDocument doc;
  doc["action"] = "timer_off_at";
  doc["entity_id"] = entityId;
  doc["time"] = time;
  publishJson(base + "/cmd", doc, false);
}

void haPublishConfig() {
  if (!mqtt.connected()) return;
  String cfg = devicesConfigJson();
  mqtt.publish((base + "/config").c_str(), cfg.c_str(), true);
  Serial.printf("Config gepubliceerd: %s\n", cfg.c_str());
}

void haLoop() {
  if (!settingsHasMqtt() || !wlanConnected()) return;

  if (mqtt.connected()) {
    mqtt.loop();
    if (discoveryPending) {
      discoveryPending = false;
      delay(500);
      publishDiscovery();
      haPublishState();
    }
    // Status bijwerken in RTC-cache
    sleepSaveHa(haStatusText().c_str(), true);
    return;
  }

  uint32_t now = millis();
  if (lastTry != 0 && now - lastTry < retryMs) return;
  lastTry = now;
  if (tryConnect()) {
    retryMs = 5000;
  } else {
    retryMs = min<uint32_t>(retryMs * 2, 60000);   // steeds iets langer wachten, max 1 min
    sleepSaveHa(haStatusText().c_str(), false);
  }
}
