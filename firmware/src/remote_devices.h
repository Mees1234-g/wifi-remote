#pragma once
// Lampen en schakelaars, sneltoetsen en de gegevens voor de infopagina's.
#include <Arduino.h>

#define MAX_DEVICES   24   // samen
#define MAX_HA_DEVICES 16   // daarvan via Home Assistant
#define MAX_FAVORITES 4

// Waar een lamp vandaan komt, blijkt uit zijn naam.
enum class Kind : uint8_t { None, Ha, Shelly, Vexon, Matter };
enum Group : uint8_t { GROUP_LAMP, GROUP_DEVICE };      // op welk tabblad hij staat
enum Route : uint8_t { ROUTE_AUTO, ROUTE_WIFI, ROUTE_BLE };

struct DeviceInfo {
  char entityId[48];     // "light.woonkamer" (Home Assistant) of "shelly/<mac>/light0"
                         // "vexon/<id>/0" of "matter/1"
  char name[24];         // bv. "Woonkamer"
  bool on;
  bool known;            // false = niet bereikbaar
  bool fresh;            // stand ontvangen sinds het wakker worden
  bool dimmable;
  uint8_t bright;        // 1-100 %, 0 = nog onbekend
  uint32_t timerAt;      // tijdstip waarop hij uitgaat (epoch), 0 = geen timer
  uint32_t localUntil;   // zolang niet overschrijven met oude waarden (millis)
  uint32_t wantUntil;    // net geschakeld: een afwijkende stand is waarschijnlijk nog de oude
  bool reported, hasReport;
  uint32_t reportAt;     // wanneer de stand voor het laatst binnenkwam (millis)
  uint32_t pollAt;       // Shelly: volgende keer de stand ophalen (millis)
  bool polling;
  uint8_t misses;
  uint8_t route;         // Shelly: automatisch, alleen wifi of alleen Bluetooth
  uint8_t group;
};

// NAN = geen gegevens
struct InfoEnergy  { float powerW; float todayKwh; bool valid; };
struct InfoClimate { float tempIn; float humidity; float tempOut; bool valid; };
struct InfoMedia   { bool playing; bool active; char title[64]; char artist[48]; int8_t volume; uint32_t localUntil; bool valid; };
struct InfoNotify  { char title[32]; char msg[96]; bool valid; };

extern DeviceInfo  devices[MAX_DEVICES];
extern uint8_t     deviceCount;
extern int8_t      favorites[MAX_FAVORITES];   // index in devices[], -1 = leeg
extern InfoEnergy  infoEnergy;
extern InfoClimate infoClimate;
extern InfoMedia   infoMedia;
extern InfoNotify  infoNotify;

extern bool devicesDirty;                      // stand veranderd: scherm meteen verversen

void   devicesLoadNvs();
void   devicesSaveNvs();
Kind   devicesKind(const char *id);
bool   devicesIsShelly(const char *id);         // "shelly/<12 tekens mac>/light0" of ".../relay0"
void   devicesClearNvs();
void   devicesSaveRtc();                       // laatste standen bewaren voor na het slapen
void   devicesLoadRtc();
bool   devicesParseStates(const char *json);   // JSON array van HA
void   devicesReport(DeviceInfo &d, bool known, bool on, bool dimmable, int bright, uint32_t timerAt);
uint8_t devicesGroupFor(const char *id);        // tabblad als er niets gekozen is
void   devicesSetOn(uint8_t i, bool on, bool sure = false);   // bevestigde opdracht; sure = de echte stand
void   devicesTick();                          // afwijkende stand na 3 s alsnog overnemen
void   energyParse(const char *json);
void   climateParse(const char *json);
void   mediaParse(const char *json);
void   notifyParse(const char *json);
String devicesConfigJson();                    // config-JSON voor HA: alleen de lampen van Home Assistant
// {"entities":[],"names":[],"favorites":[4],"routes":[],"groups":[]}. Komt de lijst van Home Assistant, dan blijft de rest staan.
bool   devicesApplyConfig(const char *json, bool fromHa);
