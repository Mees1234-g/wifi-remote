#include "remote_options.h"
#include <ArduinoJson.h>
#include <Preferences.h>

Options options = {true, false, true, false, false, false, true, true, true, true, true, true, true};

struct Field { const char *key; bool Options::*field; bool standard; };
static const Field FIELDS[] = {
  {"shelly", &Options::shelly, true},   {"vexon", &Options::vexon, false},   {"ha", &Options::ha, true},
  {"ble", &Options::ble, false},        {"net", &Options::shellyNet, false}, {"matter", &Options::matter, false},
  {"lamps", &Options::tabLamps, true},  {"devices", &Options::tabDevices, true},
  {"media", &Options::tabMedia, true},  {"house", &Options::tabHouse, true}, {"notify", &Options::tabNotify, true},
  {"help", &Options::tabHelp, true},    {"timers", &Options::timers, true},
};
static Preferences op;

void optionsLoad() {
  bool open = op.begin("opts", true);
  for (const Field &f : FIELDS) options.*f.field = open ? op.getBool(f.key, f.standard) : f.standard;
  if (open) op.end();
}

String optionsJson() {
  JsonDocument doc;
  for (const Field &f : FIELDS) doc[f.key] = options.*f.field;
  String out;
  serializeJson(doc, out);
  return out;
}

bool optionsApply(const char *json) {
  JsonDocument doc;
  if (deserializeJson(doc, json) || !doc.is<JsonObject>()) return false;
  Options next = options;
  for (const Field &f : FIELDS)
    if (doc[f.key].is<bool>()) next.*f.field = doc[f.key];
  // Matter en gewoon Bluetooth gebruiken dezelfde radio-software en kunnen niet samen.
  if (next.matter && next.ble) return false;
  if (!next.shelly) next.ble = next.shellyNet = false;
  options = next;
  op.begin("opts", false);
  for (const Field &f : FIELDS) op.putBool(f.key, options.*f.field);
  op.end();
  return true;
}

void optionsClear() {
  if (op.begin("opts", false)) {
    op.clear();
    op.end();
  }
  optionsLoad();
}
