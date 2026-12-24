#pragma once
// Paginasysteem voor het OLED-scherm: navigatie en tekenen.
#include <Arduino.h>
#include "remote_hw.h"

enum Page : uint8_t {
  PAGE_HOME = 0,
  PAGE_DEVICES,
  PAGE_TIMER,
  PAGE_ENERGY,
  PAGE_CLIMATE,
  PAGE_MEDIA,
  PAGE_MEDIA_CONTROL,
  PAGE_NOTIFY,
  PAGE_DEVICE_MENU,
  PAGE_COUNT
};

extern Page     currentPage;
extern uint8_t  uiDeviceSel;      // geselecteerd apparaat (0..n-1)
extern uint8_t  uiTimerMode;      // 0 = uit over, 1 = uit om
extern uint16_t uiTimerMinutes;   // "uit over" waarde
extern uint8_t  uiTimerHour;      // "uit om" uur
extern uint8_t  uiTimerMin;       // "uit om" minuut

void uiBegin();
void uiLoop();
void uiToggleIp();
void uiHandleKey(uint8_t key, Press type);
void uiDraw();                    // teken huidige pagina
void uiDrawCached();              // teken met RTC-cache (direct na wake)
