#pragma once
// Opdrachten naar Home Assistant, VEXON, Matter of rechtstreeks naar een Shelly. Elke opdracht krijgt een nummer en wacht op een bevestiging.
// Is er nog geen verbinding, dan blijft hij maximaal 15 seconden in de wachtrij.
#include <Arduino.h>

void actSwitch(uint8_t dev, bool announce);          // lamp omzetten
void actDim(uint8_t dev, int step);                  // helderheid, step in %
void actTimerIn(uint8_t dev, uint16_t minutes);
void actTimerAt(uint8_t dev, uint16_t minuteOfDay);
void actTimerStop(uint8_t dev);
void actMedia(const char *action);                   // "media_play_pause", "media_next_track", ...
void actVolume(int step);
void actSeek(int seconds);                           // spoelen; stappen worden opgeteld tot je loslaat
int  actSeeking();                                   // nog niet verstuurde seconden

void actAck(const char *json);                       // {"id":12,"ok":true} van Home Assistant
void actDone(uint16_t id, bool ok, const char *why, bool unreached = false);  // antwoord van Shelly of VEXON; why leeg = algemene melding
bool actDirect(uint8_t dev);                         // VEXON-lamp die ook rechtstreeks als Shelly te bedienen is
bool actCanTimer(uint8_t dev);
int  actTarget(uint8_t dev);                         // loopt er een schakelopdracht: 1 = wordt aan, 0 = uit, -1 = nee
bool actWantsNet(char *ssid, char *pass);             // Shelly-netwerk voor de oudste opdracht die nog wacht
void actLoop();
bool actBusy();                                      // nog iets onderweg: niet gaan slapen
bool actPending(uint8_t dev);                        // wordt deze lamp nu omgezet?
void actReset();                                     // lampenlijst gewijzigd: wachtrij leeg
