#pragma once
// Apparaatbeheer: tot 8 HA-entiteiten bedienen, favorieten, en info-data.
#include <Arduino.h>

#define MAX_DEVICES   8
#define MAX_FAVORITES 4

struct DeviceInfo {
  char entityId[48];     // bv. "light.woonkamer"
  char name[24];         // bv. "Woonkamer"
  bool stateOn;
  bool stateKnown;
};

struct InfoEnergy  { float powerW; float todayKwh; bool valid; };
struct InfoClimate { float tempIn; float humidity; float tempOut; bool valid; };
struct InfoMedia   { char state[12]; char title[40]; char artist[32]; bool valid; };
struct InfoNotify  { char title[32]; char msg[64]; uint32_t at; bool valid; };

extern DeviceInfo devices[MAX_DEVICES];
extern uint8_t    deviceCount;
extern int8_t     favorites[MAX_FAVORITES];   // index in devices[], -1 = leeg
extern InfoEnergy  infoEnergy;
extern InfoClimate infoClimate;
extern InfoMedia   infoMedia;
extern InfoNotify  infoNotify;

void   devicesLoadNvs();
void   devicesSaveNvs();
void   devicesClearNvs();
void   devicesParseStates(const char *json);  // JSON array van HA
void   energyParse(const char *json);
void   climateParse(const char *json);
void   mediaParse(const char *json);
void   notifyParse(const char *json);
String devicesConfigJson();                   // config-JSON voor HA
bool devicesApplyConfig(const char *json);
