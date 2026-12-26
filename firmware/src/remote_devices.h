#pragma once
// Lampen en schakelaars (maximaal 8), sneltoetsen en de gegevens voor de infopagina's.
#include <Arduino.h>

#define MAX_DEVICES   8
#define MAX_FAVORITES 4

struct DeviceInfo {
  char entityId[48];     // bv. "light.woonkamer"
  char name[24];         // bv. "Woonkamer"
  bool on;
  bool known;            // false = Home Assistant heeft geen contact met deze lamp
  bool dimmable;
  uint8_t bright;        // 1-100 %, 0 = nog onbekend
  uint32_t timerAt;      // tijdstip waarop hij uitgaat (epoch), 0 = geen timer
  uint32_t localUntil;   // zolang niet overschrijven met oude waarden (millis)
};

// NAN = geen gegevens
struct InfoEnergy  { float powerW; float todayKwh; bool valid; };
struct InfoClimate { float tempIn; float humidity; float tempOut; bool valid; };
struct InfoMedia   { bool playing; bool active; char title[64]; char artist[48]; int8_t volume; uint32_t localUntil; bool valid; };
struct InfoNotify  { char title[32]; char msg[96]; bool valid; };

extern DeviceInfo  devices[MAX_DEVICES];
extern uint8_t     deviceCount;
extern int8_t      favorites[MAX_FAVORITES];   // index in devices[], -1 = leeg
extern bool        statesFresh;                // standen ontvangen sinds het wakker worden
extern InfoEnergy  infoEnergy;
extern InfoClimate infoClimate;
extern InfoMedia   infoMedia;
extern InfoNotify  infoNotify;

void   devicesLoadNvs();
void   devicesSaveNvs();
void   devicesClearNvs();
void   devicesSaveRtc();                       // laatste standen bewaren voor na het slapen
void   devicesLoadRtc();
bool   devicesParseStates(const char *json);   // JSON array van HA
void   energyParse(const char *json);
void   climateParse(const char *json);
void   mediaParse(const char *json);
void   notifyParse(const char *json);
String devicesConfigJson();                    // config-JSON voor HA
bool   devicesApplyConfig(const char *json);   // {"entities":[],"names":[],"favorites":[4]}
