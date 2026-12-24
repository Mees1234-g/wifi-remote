#pragma once
// Deep sleep met ext1 wake-up op de knoppenmatrix.
//
// De rijen worden laag gehouden in deep sleep (gpio_hold), de kolommen
// hebben een interne pull-up. Elke knopdruk trekt een kolom laag -> wake-up.
//
// In RTC-geheugen wordt de laatste wifi-verbinding (kanaal en BSSID) bewaard
// zodat we na wake-up in ~300 ms verbonden zijn in plaats van ~2 s.

#include <Arduino.h>

// RTC-geheugen: overleeft deep sleep
struct RtcCache {
  uint32_t magic;          // 0xCA01 als de cache geldig is
  uint8_t  wifiBssid[6];   // BSSID van het laatste access point
  uint8_t  wifiChannel;    // kanaal
  uint8_t  batPct;         // laatst gemeten accu-%
  float    batV;           // laatst gemeten spanning
  int8_t   rssi;           // laatst gemeten signaalsterkte
  uint32_t sleepCount;     // hoe vaak we al geslapen hebben
  char     haStatus[24];   // "verbonden", "verbinden...", etc.
  bool     haWasConnected; // was HA verbonden voor we gingen slapen?
  char     clockStr[6];    // "HH:MM\0"
};

extern RtcCache rtcCache;

void     sleepBegin();             // init bij power-on of wake
void     sleepSaveWifi();          // wifi channel+BSSID opslaan in RTC
void     sleepSaveClock(const char *hhmm);
void     sleepSaveBattery(uint8_t pct, float v);
void     sleepSaveHa(const char *status, bool connected);
bool     sleepHasCache();          // is de RTC-cache geldig?
bool     sleepIsWakeFromSleep();   // kwamen we uit deep sleep?
bool     sleepRetryPending();
void     sleepEnter();             // ga slapen (keert niet terug)
bool     sleepUsbConnected();      // is USB aangesloten op een PC?
uint32_t sleepIdleMs();            // hoe lang geen knop ingedrukt
void     sleepResetIdle();         // idle-timer resetten (na knopdruk of activiteit)
