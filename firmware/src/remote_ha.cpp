#include "remote_ha.h"
#include "remote_settings.h"
#include "remote_state.h"
#include "remote_version.h"
#include "remote_wlan.h"
#include "remote_sleep.h"
#include "remote_devices.h"
#include "remote_actions.h"
#include "remote_ui.h"
#include <Preferences.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>

static WiFiClient net;
static PubSubClient mqtt(net);
static String base;            // wifiremote/<id>
static String availTopic;      // wifiremote/<id>/status
static uint32_t lastTry = 0;
static uint32_t retryMs = 2000;
static int lastRc = 0;
RTC_DATA_ATTR static bool haDown = false;   // vorige poging mislukt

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
  // Hij meldt zich minstens elke 6 uur. Hoort HA 13 uur niets, dan is de accu waarschijnlijk leeg.
  doc["expire_after"] = 13 * 3600;
  doc["availability_topic"] = availTopic;
  addDevice(doc);
  publishJson(String(DISCOVERY) + "/sensor/" + id + "/" + obj + "/config", doc, true);
}

// Discovery is "retained": de broker bewaart hem. Alleen opnieuw sturen als er iets veranderd is.
static void publishDiscovery() {
  String id = deviceId();
  String sig = String(FW_VERSION) + "|" + settings.name + "|" + wlanIp() + "|" + settings.mqttHost;
  Preferences p;
  if (p.begin("disc", true)) {
    bool same = p.getString("sig", "") == sig;
    p.end();
    if (same && sleepIsWakeFromSleep()) return;
  }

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
  if (p.begin("disc", false)) {
    if (p.getString("sig", "") != sig) p.putString("sig", sig);
    p.end();
  }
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
  if (!mqtt.connected() || (type != Press::Short && type != Press::Long)) return;
  bool lng = type == Press::Long;
  String action = String(keyId(key)) + (lng ? "_long" : "_short");
  mqtt.publish((base + "/action").c_str(), action.c_str(), false);

  JsonDocument doc;
  doc["event_type"] = lng ? "long_press" : "press";
  publishJson(base + "/event/" + keyId(key), doc, false);
}

void haDisconnect() {
  if (!mqtt.connected()) return;
  // Bewust "online" laten staan: slapen is normaal. Blijft hij te lang stil, dan
  // verlopen de sensoren vanzelf (expire_after).
  haPublishState();
  mqtt.disconnect();
  Serial.println("MQTT: netjes afgesloten voor sleep");
}

static void onMessage(char *topic, uint8_t *payload, unsigned int len) {
  // Kopie met afsluitende nul: het lezen en versturen delen dezelfde buffer.
  String sub = String(topic).substring(base.length());
  char *msg = (char *)malloc(len + 1);
  if (!msg) return;
  memcpy(msg, payload, len);
  msg[len] = '\0';

  if (sub == "/devices") devicesParseStates(msg);
  else if (sub == "/ack") actAck(msg);
  else if (sub == "/config/set") {
    if (devicesApplyConfig(msg, true)) {
      actReset();
      uiDevicesChanged();
      uiToast("Lampen bijgewerkt");
      haPublishConfig();
    } else uiToast("Lijst past niet (max 24)");
    sleepResetIdle();
  }
  else if (sub == "/info/energy")  energyParse(msg);
  else if (sub == "/info/climate") climateParse(msg);
  else if (sub == "/info/media")   mediaParse(msg);
  else if (sub == "/notify")       notifyParse(msg);
  free(msg);
}

static bool tryConnect() {
  String host = settings.mqttHost;
  // ESP32 lost ".local"-namen niet vanzelf op; dat doen we via mDNS en onthouden we.
  bool local = host.endsWith(".local");
  if (local) {
    if (!rtcCache.mqttIp) {
      IPAddress ip = MDNS.queryHost(host.substring(0, host.length() - 6), 2000);
      if (ip == IPAddress()) {
        Serial.printf("MQTT: kan %s niet vinden via mDNS\n", host.c_str());
        lastRc = -2;
        return false;
      }
      rtcCache.mqttIp = (uint32_t)ip;
    }
    mqtt.setServer(IPAddress(rtcCache.mqttIp), settings.mqttPort);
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
    rtcCache.mqttIp = 0;   // misschien heeft de broker een ander adres gekregen
    Serial.printf("MQTT: mislukt, %s\n", haStatusText().c_str());
    return false;
  }
  lastRc = 0;
  Serial.println("MQTT: verbonden");
  mqtt.publish(availTopic.c_str(), "online", true);
  for (const char *sub : {"/ack", "/devices", "/config/set", "/info/energy", "/info/climate", "/info/media", "/notify"})
    mqtt.subscribe((base + sub).c_str());
  // Eerst wat er al klaarstaat (een druk tijdens het verbinden), daarna de rest.
  actLoop();
  haPublishConfig();     // hierop stuurt Home Assistant de actuele standen
  haPublishState();
  publishDiscovery();
  return true;
}

void haBegin() {
  base = "wifiremote/" + deviceId();
  availTopic = base + "/status";
  mqtt.setBufferSize(4096);   // discovery en lampstanden zijn groter dan de standaard 256 bytes
  mqtt.setKeepAlive(30);
  mqtt.setSocketTimeout(3);
  mqtt.setCallback(onMessage);
  net.setConnectionTimeout(2000);   // max 2 s blokkeren als de broker niet antwoordt
}

bool haPublish(const char *sub, const char *payload) {
  return mqtt.connected() && mqtt.publish((base + sub).c_str(), payload, false);
}

void haClearNotify() {
  if (mqtt.connected()) mqtt.publish((base + "/notify").c_str(), (const uint8_t *)"", 0, true);
}

void haPublishConfig() {
  if (!mqtt.connected()) return;
  String cfg = devicesConfigJson();
  mqtt.publish((base + "/config").c_str(), cfg.c_str(), true);
}

void haLoop() {
  if (!settingsHasMqtt() || !wlanHome()) return;
  if (mqtt.connected()) {
    mqtt.loop();
    return;
  }
  uint32_t now = millis();
  if (lastTry != 0 && now - lastTry < retryMs) return;
  // Verbinden kan een paar seconden blokkeren. Lukte het de vorige keer niet, wacht dan tot
  // er even geen knop is gebruikt, zodat de Shelly's gewoon vlot blijven werken.
  if (haDown && sleepIdleMs() < 1500) return;
  haDown = !tryConnect();
  if (!haDown) retryMs = 2000;
  else retryMs = min<uint32_t>(retryMs * 2, 60000);   // steeds iets langer wachten, max 1 min
  lastTry = millis();
}
