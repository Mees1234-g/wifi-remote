#include "remote_ui.h"
#include "remote_devices.h"
#include "remote_ha.h"
#include "remote_wlan.h"
#include "remote_state.h"
#include "remote_settings.h"
#include "remote_sleep.h"
#include "remote_power.h"
#include "remote_clock.h"

Page     currentPage    = PAGE_HOME;
uint8_t  uiDeviceSel    = 0;
uint8_t  uiTimerMode    = 0;
uint16_t uiTimerMinutes = 30;
uint8_t  uiTimerHour    = 23;
uint8_t  uiTimerMin     = 0;
static uint8_t mediaMenuSel = 1;

static const char *pageLabel[] = {
  "Home", "Apparaten", "Timer",
  "Energie", "Klimaat", "Muziek", "Muziekbediening", "Meldingen", "Apparaat"
};

// ── helpers ──────────────────────────────────────────────

static void drawFit(int x, int y, const char *s, int maxW) {
  String str(s);
  while (str.length() > 1 && oled->getUTF8Width(str.c_str()) > maxW)
    str.remove(str.length() - 1);
  if (oled->getUTF8Width(s) > maxW) str += "..";
  oled->drawUTF8(x, y, str.c_str());
}

static void drawStatusBar(const char *title) {
  oled->setFont(u8g2_font_7x13B_tf);
  oled->drawUTF8(0, 11, clockTime().c_str());
  if (title) {
    oled->setFont(u8g2_font_5x8_tf);
    drawFit(38, 10, title, 43);
    oled->setFont(u8g2_font_7x13B_tf);
  }

  // batterij %
  char buf[8];
  snprintf(buf, sizeof(buf), "%u%%", rt.batPct);
  int bw = oled->getUTF8Width(buf);
  oled->drawUTF8(128 - bw, 11, buf);

  // wifi-balkjes
  int wx = 128 - bw - 16;
  if (wlanConnected()) {
    int rssi = wlanRssi();
    int bars = rssi > -50 ? 3 : rssi > -70 ? 2 : 1;
    for (int i = 0; i < 3; i++) {
      int h = 3 + i * 3, x = wx + i * 4;
      if (i < bars) oled->drawBox(x, 11 - h, 3, h);
      else          oled->drawFrame(x, 11 - h, 3, h);
    }
  }
  oled->drawHLine(0, 13, 128);
}

static void drawNavHint() {
  oled->setFont(u8g2_font_5x8_tf);
  oled->drawUTF8(1, 63, "<  >");
  int cw = oled->getUTF8Width(pageLabel[currentPage]);
  oled->drawUTF8(64 - cw / 2, 63, pageLabel[currentPage]);
}

// ── pagina's ─────────────────────────────────────────────

static uint8_t menuItem = 0;
static uint8_t brightness = 80;
static int8_t pendingFavorite = -1;
static uint32_t pendingAt = 0;
static String feedback;
static uint32_t feedbackAt = 0;
static bool ipVisible = false;
static uint8_t powerItem = 0;
static const uint16_t powerTimes[] = {15, 30, 60, 120, 300, 600};

void uiToggleIp() {
  ipVisible = !ipVisible;
  powerItem = 0;
}

static void drawIp() {
  drawStatusBar("Instellen");
  oled->setFont(u8g2_font_6x12_tf);
  String ip = wlanConnected() ? wlanIp() : (wlanApActive() ? wlanApIp() : "geen verbinding");
  drawFit(0, 25, ("IP: " + ip).c_str(), 128);
  char timeout[24];
  snprintf(timeout, sizeof(timeout), "Slaap: %u sec", powerTimeoutSeconds());
  const char *rows[] = {timeout, powerAlwaysOn() ? "Aanblijven: AAN" : "Aanblijven: UIT"};
  for (uint8_t i = 0; i < 2; i++) {
    int y = 39 + i * 13;
    if (i == powerItem) {
      oled->drawBox(0, y - 10, 128, 12);
      oled->setDrawColor(0);
    }
    oled->drawUTF8(2, y, rows[i]);
    oled->setDrawColor(1);
  }
  oled->setFont(u8g2_font_5x8_tf);
  oled->drawUTF8(0, 63, "^v kies  OK wijzig");
}

static const char *deviceName(uint8_t i) {
  return devices[i].name[0] ? devices[i].name : devices[i].entityId;
}

static void drawSetup() {
  drawStatusBar("Setup");
  oled->setFont(u8g2_font_6x12_tf);
  oled->drawUTF8(0, 26, "Verbind met wifi:");
  drawFit(0, 38, wlanApSsid().c_str(), 128);
  oled->drawUTF8(0, 51, "Open in browser:");
  drawFit(0, 63, wlanApIp().c_str(), 128);
}

static void drawHome() {
  drawStatusBar(nullptr);
  oled->setFont(u8g2_font_6x12_tf);
  if (!deviceCount) {
    oled->drawUTF8(0, 29, "Geen apparaten.");
    oled->drawUTF8(0, 43, "Stel in via webpagina.");
    if (wlanConnected()) drawFit(0, 58, wlanIp().c_str(), 128);
    return;
  }
  if (uiDeviceSel >= deviceCount) uiDeviceSel = 0;
  uint8_t start = uiDeviceSel >= 4 ? uiDeviceSel - 3 : 0;
  for (uint8_t row = 0; row < 4 && start + row < deviceCount; row++) {
    uint8_t i = start + row;
    int y = 26 + row * 12;
    bool selected = i == uiDeviceSel;
    if (selected) {
      oled->drawBox(0, y - 10, 128, 12);
      oled->setDrawColor(0);
    }
    drawFit(2, y, deviceName(i), 88);
    const char *state = devices[i].stateKnown ? (devices[i].stateOn ? "AAN" : "UIT") : "?";
    oled->drawUTF8(126 - oled->getUTF8Width(state), y, state);
    oled->setDrawColor(1);
  }
  if (feedback.length() && millis() - feedbackAt < 2000) {
    oled->setDrawColor(0);
    oled->drawBox(0, 53, 128, 11);
    oled->setDrawColor(1);
    drawFit(2, 63, feedback.c_str(), 124);
  }
}

static void drawDeviceMenu() {
  if (uiDeviceSel >= deviceCount) return;
  drawStatusBar(deviceName(uiDeviceSel));
  oled->setFont(u8g2_font_6x12_tf);
  const char *labels[] = {"Aan / uit", "Helderheid", "Uit over...", "Uit om..."};
  for (uint8_t i = 0; i < 4; i++) {
    int y = 26 + i * 12;
    if (i == menuItem) {
      oled->drawBox(0, y - 10, 128, 12);
      oled->setDrawColor(0);
    }
    oled->drawUTF8(2, y, labels[i]);
    if (i == 1) {
      char b[8]; snprintf(b, sizeof(b), "%u%%", brightness);
      oled->drawUTF8(126 - oled->getUTF8Width(b), y, b);
    }
    oled->setDrawColor(1);
  }
}

static void drawDevices() {
  drawStatusBar("Apparaten");
  oled->setFont(u8g2_font_6x12_tf);

  if (deviceCount == 0) {
    oled->drawUTF8(0, 30, "Geen apparaten.");
    oled->drawUTF8(0, 42, "Stel in via de");
    oled->drawUTF8(0, 54, "webinterface.");
    return;
  }

  uint8_t start = 0;
  if (uiDeviceSel >= 4) start = uiDeviceSel - 3;

  for (uint8_t i = 0; i < 4 && (start + i) < deviceCount; i++) {
    uint8_t idx = start + i;
    int y = 26 + i * 12;
    if (idx == uiDeviceSel) oled->drawStr(0, y, ">");
    const char *nm = devices[idx].name[0] ? devices[idx].name
                                          : devices[idx].entityId;
    drawFit(10, y, nm, 104);
    if (devices[idx].stateKnown) {
      if (devices[idx].stateOn) oled->drawDisc(122, y - 4, 3);
      else                      oled->drawCircle(122, y - 4, 3);
    } else {
      oled->drawStr(120, y, "?");
    }
  }
  // scrollbar
  if (deviceCount > 4) {
    int bh = max(4, 48 / (int)deviceCount);
    int by = 15 + (48 - bh) * uiDeviceSel / (deviceCount - 1);
    oled->drawBox(126, by, 2, bh);
  }
}

static void drawTimer() {
  drawStatusBar("Timer");
  oled->setFont(u8g2_font_6x12_tf);

  if (deviceCount == 0 || uiDeviceSel >= deviceCount) {
    oled->drawUTF8(0, 30, "Selecteer eerst");
    oled->drawUTF8(0, 42, "een apparaat.");
    return;
  }
  const char *nm = devices[uiDeviceSel].name[0]
                     ? devices[uiDeviceSel].name
                     : devices[uiDeviceSel].entityId;
  drawFit(0, 26, nm, 128);
  oled->drawHLine(0, 28, 128);

  char buf[20];
  if (uiTimerMode == 0) {
    oled->drawUTF8(10, 42, "< Uit over >");
    if (uiTimerMinutes >= 60)
      snprintf(buf, sizeof(buf), "%u:%02u uur",
               uiTimerMinutes / 60, uiTimerMinutes % 60);
    else
      snprintf(buf, sizeof(buf), "%u min", uiTimerMinutes);
  } else {
    oled->drawUTF8(14, 42, "< Uit om >");
    snprintf(buf, sizeof(buf), "%02u:%02u", uiTimerHour, uiTimerMin);
  }

  oled->setFont(u8g2_font_7x13B_tf);
  int tw = oled->getUTF8Width(buf);
  oled->drawUTF8(64 - tw / 2, 56, buf);

  oled->setFont(u8g2_font_5x8_tf);
  oled->drawUTF8(0, 63, "^v=waarde  OK=start");
}

static void drawEnergy() {
  drawStatusBar("Energie");
  oled->setFont(u8g2_font_6x12_tf);
  if (!infoEnergy.valid) {
    oled->drawUTF8(0, 34, "Geen data.");
    drawNavHint();
    return;
  }
  char buf[32];
  snprintf(buf, sizeof(buf), "Vermogen: %.0f W", infoEnergy.powerW);
  oled->drawUTF8(0, 30, buf);
  snprintf(buf, sizeof(buf), "Vandaag:  %.1f kWh", infoEnergy.todayKwh);
  oled->drawUTF8(0, 44, buf);
  drawNavHint();
}

static void drawClimate() {
  drawStatusBar("Klimaat");
  oled->setFont(u8g2_font_6x12_tf);
  if (!infoClimate.valid) {
    oled->drawUTF8(0, 34, "Geen data.");
    drawNavHint();
    return;
  }
  char buf[32];
  snprintf(buf, sizeof(buf), "Binnen: %.1f C", infoClimate.tempIn);
  oled->drawUTF8(0, 28, buf);
  snprintf(buf, sizeof(buf), "Vocht:  %.0f%%", infoClimate.humidity);
  oled->drawUTF8(0, 40, buf);
  snprintf(buf, sizeof(buf), "Buiten: %.1f C", infoClimate.tempOut);
  oled->drawUTF8(0, 52, buf);
  drawNavHint();
}

static void drawMedia() {
  drawStatusBar("Muziek");
  oled->setFont(u8g2_font_6x12_tf);
  if (!infoMedia.valid || strcmp(infoMedia.state, "idle") == 0) {
    oled->drawUTF8(0, 34, "Niets afspelen.");
  } else {
    oled->drawUTF8(0, 28, infoMedia.state);
    oled->setFont(u8g2_font_7x13B_tf);
    drawFit(0, 42, infoMedia.title, 128);
    oled->setFont(u8g2_font_6x12_tf);
    drawFit(0, 54, infoMedia.artist, 128);
  }
  oled->drawUTF8(0, 63, "OK = bediening");
}

static void drawMediaControl() {
  drawStatusBar("Muziekbediening");
  static const char *labels[] = {
    "Terug", "Start / pauze", "Volume harder", "Volume zachter",
    "Vorig nummer", "Volgend nummer", "Stop"
  };
  oled->setFont(u8g2_font_6x12_tf);
  if (mediaMenuSel == 0) {
    oled->drawBox(0, 15, 128, 12);
    oled->setDrawColor(0);
  }
  oled->drawUTF8(2, 25, "< Terug");
  oled->setDrawColor(1);

  uint8_t firstAction = mediaMenuSel >= 4 ? mediaMenuSel - 2 : 1;
  for (uint8_t row = 0; row < 3 && firstAction + row < 7; row++) {
    uint8_t item = firstAction + row;
    int y = 37 + row * 10;
    if (item == mediaMenuSel) {
      oled->drawBox(0, y - 9, 128, 10);
      oled->setDrawColor(0);
    }
    oled->drawUTF8(2, y, labels[item]);
    oled->setDrawColor(1);
  }
  oled->setFont(u8g2_font_4x6_tf);
  oled->drawUTF8(0, 63, "Omhoog/omlaag kiezen  OK uitvoeren");
}

static void drawNotify() {
  drawStatusBar("Melding");
  oled->setFont(u8g2_font_6x12_tf);
  if (!infoNotify.valid) {
    oled->drawUTF8(0, 34, "Geen meldingen.");
    drawNavHint();
    return;
  }
  oled->setFont(u8g2_font_7x13B_tf);
  drawFit(0, 28, infoNotify.title, 128);
  oled->setFont(u8g2_font_6x12_tf);
  // 2 regels voor bericht
  String msg(infoNotify.msg);
  if (oled->getUTF8Width(msg.c_str()) <= 128) {
    oled->drawUTF8(0, 42, msg.c_str());
  } else {
    // knip op ~21 tekens per regel
    int cut = min((int)msg.length(), 21);
    while (cut > 0 && msg[cut] != ' ') cut--;
    if (cut == 0) cut = 21;
    drawFit(0, 42, msg.substring(0, cut).c_str(), 128);
    drawFit(0, 54, msg.substring(cut + 1).c_str(), 128);
  }
  drawNavHint();
}

// ── publiek ──────────────────────────────────────────────

void uiBegin() {
  currentPage = PAGE_HOME;
  uiDeviceSel = 0;
}

void uiDraw() {
  if (!oled) return;
  oled->clearBuffer();
  if (ipVisible) {
    drawIp();
    oled->sendBuffer();
    return;
  }
  if ((!settingsHasWifi() || rt.setupMode) && wlanApActive()) {
    drawSetup();
    oled->sendBuffer();
    return;
  }
  switch (currentPage) {
    case PAGE_DEVICE_MENU: drawDeviceMenu(); break;
    case PAGE_HOME:    drawHome();    break;
    case PAGE_DEVICES: drawDevices(); break;
    case PAGE_TIMER:   drawTimer();   break;
    case PAGE_ENERGY:  drawEnergy();  break;
    case PAGE_CLIMATE: drawClimate(); break;
    case PAGE_MEDIA:   drawMedia();   break;
    case PAGE_MEDIA_CONTROL: drawMediaControl(); break;
    case PAGE_NOTIFY:  drawNotify();  break;
    default: break;
  }
  oled->sendBuffer();
}

void uiDrawCached() {
  if (!oled) return;
  oled->clearBuffer();
  oled->setFont(u8g2_font_7x13B_tf);
  extern RtcCache rtcCache;
  if (sleepHasCache()) {
    oled->drawUTF8(0, 11, rtcCache.clockStr);
    char buf[8];
    snprintf(buf, sizeof(buf), "%u%%", rtcCache.batPct);
    int bw = oled->getUTF8Width(buf);
    oled->drawUTF8(128 - bw, 11, buf);
    oled->drawHLine(0, 13, 128);
    oled->setFont(u8g2_font_6x12_tf);
    oled->drawUTF8(0, 30, rtcCache.haStatus);
    oled->drawUTF8(0, 44, "Verbinden...");
  } else {
    oled->drawUTF8(0, 30, "Opstarten...");
  }
  oled->sendBuffer();
}

static void showFeedback(const String &text) {
  feedback = text;
  feedbackAt = millis();
}

void uiLoop() {
  if (pendingFavorite < 0) return;
  if (millis() - pendingAt > 15000) {
    pendingFavorite = -1;
    showFeedback("Geen HA verbinding");
  } else if (haConnected()) {
    int i = favorites[pendingFavorite];
    pendingFavorite = -1;
    if (i >= 0 && i < deviceCount) {
      haPublishCmd("toggle", devices[i].entityId);
      showFeedback("Opdracht verstuurd");
    }
  }
}

void uiHandleKey(uint8_t key, Press type) {
  sleepResetIdle();
  if (ipVisible) {
    if (type != Press::Short) return;
    if (key == KEY_UP) powerItem = 0;
    else if (key == KEY_DOWN) powerItem = 1;
    else if (key == KEY_OK || key == KEY_LEFT || key == KEY_RIGHT) {
      if (powerItem == 1) powerSetAlwaysOn(!powerAlwaysOn());
      else {
        const int count = sizeof(powerTimes) / sizeof(powerTimes[0]);
        int i = 0;
        while (i < count && powerTimes[i] != powerTimeoutSeconds()) i++;
        int step = key == KEY_LEFT ? -1 : 1;
        i = (i + step + count) % count;
        powerSetTimeoutSeconds(powerTimes[i]);
      }
    }
    return;
  }
  // F-toetsen werken op alle pagina's. Een korte druk tijdens het verbinden
  // wordt maximaal 15 seconden bewaard.
  if (key == KEY_F1 || key == KEY_F2 || key == KEY_F3 || key == KEY_F4) {
    if (type != Press::Short) return;
    int f = key == KEY_F1 ? 0 : key == KEY_F2 ? 1 : key == KEY_F3 ? 2 : 3;
    int i = favorites[f];
    if (i < 0 || i >= deviceCount) { showFeedback("Geen koppeling"); return; }
    if (haConnected()) {
      haPublishCmd("toggle", devices[i].entityId);
      showFeedback("Opdracht verstuurd");
    } else {
      pendingFavorite = f;
      pendingAt = millis();
      showFeedback("Wacht op HA...");
    }
    return;
  }

  switch (currentPage) {
    // ── Home ──
    case PAGE_HOME:
      if (key == KEY_UP && uiDeviceSel > 0) uiDeviceSel--;
      else if (key == KEY_DOWN && uiDeviceSel + 1 < deviceCount) uiDeviceSel++;
      else if (key == KEY_OK && deviceCount) { menuItem = 0; currentPage = PAGE_DEVICE_MENU; }
      else if (key == KEY_RIGHT) currentPage = PAGE_ENERGY;
      else if (key == KEY_LEFT) currentPage = PAGE_NOTIFY;
      break;

    case PAGE_DEVICE_MENU:
      if (!deviceCount || uiDeviceSel >= deviceCount) { currentPage = PAGE_HOME; break; }
      if (key == KEY_LEFT) currentPage = PAGE_HOME;
      else if (key == KEY_UP && menuItem > 0) menuItem--;
      else if (key == KEY_DOWN && menuItem < 3) menuItem++;
      else if (menuItem == 1 && (key == KEY_RIGHT || key == KEY_OK)) {
        brightness = brightness >= 100 ? 10 : brightness + 10;
        if (haConnected()) haPublishBrightness(devices[uiDeviceSel].entityId, brightness);
        else showFeedback("Geen HA verbinding");
      } else if (key == KEY_OK && menuItem == 0) {
        if (haConnected()) haPublishCmd("toggle", devices[uiDeviceSel].entityId);
        else showFeedback("Geen HA verbinding");
      } else if (key == KEY_OK && menuItem >= 2) {
        uiTimerMode = menuItem - 2;
        currentPage = PAGE_TIMER;
      }
      break;

    // ── Apparaten ──
    case PAGE_DEVICES:
      if (key == KEY_UP && uiDeviceSel > 0)
        uiDeviceSel--;
      else if (key == KEY_DOWN && uiDeviceSel + 1 < deviceCount)
        uiDeviceSel++;
      else if (key == KEY_OK && type == Press::Short && uiDeviceSel < deviceCount) {
        // toggle apparaat
        haPublishCmd("toggle", devices[uiDeviceSel].entityId);
      }
      else if (key == KEY_RIGHT) currentPage = PAGE_TIMER;
      else if (key == KEY_LEFT)  currentPage = PAGE_HOME;
      // F1-F4 sneltoetsen
      else if (key == KEY_F1 && favorites[0] >= 0)
        haPublishCmd("toggle", devices[favorites[0]].entityId);
      else if (key == KEY_F2 && favorites[1] >= 0)
        haPublishCmd("toggle", devices[favorites[1]].entityId);
      else if (key == KEY_F3 && favorites[2] >= 0)
        haPublishCmd("toggle", devices[favorites[2]].entityId);
      else if (key == KEY_F4 && favorites[3] >= 0)
        haPublishCmd("toggle", devices[favorites[3]].entityId);
      break;

    // ── Timer ──
    case PAGE_TIMER:
      if (key == KEY_LEFT)  { currentPage = PAGE_HOME; break; }
      if (key == KEY_RIGHT) { currentPage = PAGE_ENERGY;  break; }
      if (key == KEY_OK && type == Press::Long) {
        uiTimerMode = 1 - uiTimerMode;
        break;
      }
      if (uiTimerMode == 0) {           // "uit over"
        if (key == KEY_UP)   uiTimerMinutes = min((uint16_t)480,
                                                  (uint16_t)(uiTimerMinutes + 5));
        if (key == KEY_DOWN) uiTimerMinutes = max((uint16_t)5,
                                                  (uint16_t)(uiTimerMinutes - 5));
        if (key == KEY_OK && type == Press::Short && uiDeviceSel < deviceCount) {
          haPublishTimerIn(devices[uiDeviceSel].entityId, uiTimerMinutes);
          currentPage = PAGE_HOME;
        }
      } else {                           // "uit om"
        if (key == KEY_UP)   uiTimerMin = (uiTimerMin + 15) % 60;
        if (key == KEY_DOWN) {
          if (uiTimerMin >= 15) uiTimerMin -= 15;
          else { uiTimerMin = 45; uiTimerHour = (uiTimerHour + 23) % 24; }
        }
        if (key == KEY_UP && uiTimerMin == 0)
          uiTimerHour = (uiTimerHour + 1) % 24;
        if (key == KEY_OK && type == Press::Short && uiDeviceSel < deviceCount) {
          char t[6];
          snprintf(t, sizeof(t), "%02u:%02u", uiTimerHour, uiTimerMin);
          haPublishTimerAt(devices[uiDeviceSel].entityId, t);
          currentPage = PAGE_HOME;
        }
      }
      break;

    // ── Info-pagina's ──
    case PAGE_ENERGY:
      if (key == KEY_LEFT)  currentPage = PAGE_HOME;
      if (key == KEY_RIGHT) currentPage = PAGE_CLIMATE;
      break;
    case PAGE_CLIMATE:
      if (key == KEY_LEFT)  currentPage = PAGE_ENERGY;
      if (key == KEY_RIGHT) currentPage = PAGE_MEDIA;
      break;
    case PAGE_MEDIA:
      if (key == KEY_LEFT) currentPage = PAGE_CLIMATE;
      else if (key == KEY_RIGHT) currentPage = PAGE_NOTIFY;
      else if (key == KEY_OK && type == Press::Short) {
        mediaMenuSel = 1;
        currentPage = PAGE_MEDIA_CONTROL;
      }
      break;
    case PAGE_MEDIA_CONTROL:
      if (key == KEY_LEFT && type == Press::Long) currentPage = PAGE_MEDIA;
      else if (type == Press::Short && key == KEY_UP && mediaMenuSel > 0) mediaMenuSel--;
      else if (type == Press::Short && key == KEY_DOWN && mediaMenuSel < 6) mediaMenuSel++;
      else if (type == Press::Short && key == KEY_OK) {
        if (mediaMenuSel == 0) currentPage = PAGE_MEDIA;
        else if (haConnected()) {
          static const char *actions[] = {
            "", "media_play_pause", "volume_up", "volume_down",
            "media_previous_track", "media_next_track", "media_stop"
          };
          haPublishCmd(actions[mediaMenuSel], "media_player");
        }
      }
      break;
    case PAGE_NOTIFY:
      if (key == KEY_LEFT)  currentPage = PAGE_MEDIA;
      if (key == KEY_RIGHT) currentPage = PAGE_HOME;
      break;

    default: break;
  }
}
