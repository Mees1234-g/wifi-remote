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
  uint32_t magic;          // RTC_MAGIC als de wifi-cache geldig is
  uint8_t  wifiBssid[6];   // BSSID van het laatste access point
  uint8_t  wifiChannel;    // kanaal
  uint32_t mqttIp;         // laatst gevonden adres van de broker (bij .local-namen)
  uint32_t sleepCount;     // hoe vaak we al geslapen hebben
};

extern RtcCache rtcCache;

void     sleepBegin();             // init bij power-on of wake
void     sleepSaveWifi();          // wifi channel+BSSID opslaan in RTC
void     sleepForgetWifi();        // cache wissen: volgende keer alle access points zoeken
bool     sleepHasCache();          // is de RTC-cache geldig?
bool     sleepIsWakeFromSleep();   // gewekt door een knop?
bool     sleepRetryPending();
bool     sleepReportDue();         // 6 uur geslapen: accu melden
void     sleepReported();
void     sleepEnter();             // ga slapen (keert niet terug)
uint32_t sleepIdleMs();            // hoe lang geen activiteit
void     sleepResetIdle();         // idle-timer resetten (na knopdruk of activiteit)
