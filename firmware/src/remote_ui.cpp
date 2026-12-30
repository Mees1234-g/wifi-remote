#include "remote_ui.h"
#include "remote_hw.h"
#include "remote_actions.h"
#include "remote_clock.h"
#include "remote_devices.h"
#include "remote_ha.h"
#include "remote_options.h"
#include "remote_power.h"
#include "remote_settings.h"
#include "remote_state.h"
#include "remote_version.h"
#include "remote_wlan.h"
#include "qrcodegen.h"

enum Tab : uint8_t { TAB_LAMPS, TAB_DEVICES, TAB_MEDIA, TAB_HOUSE, TAB_NOTIFY, TAB_HELP, TAB_COUNT };
enum View : uint8_t { VIEW_TABS, VIEW_LAMP, VIEW_SETTINGS };
enum LampPage : uint8_t { LP_SWITCH, LP_DIM, LP_IN, LP_AT, LP_MAX };

RTC_DATA_ATTR static uint8_t chosen[2] = {};  // laatst gekozen lamp en apparaat, ook na het slapen
static uint8_t selected = 0;                  // plek in devices[]
RTC_DATA_ATTR static uint8_t hintsShown = 0;

static View view = VIEW_TABS;
static Tab tab = TAB_LAMPS;
static uint8_t lampItem = 0, setItem = 0, helpTop = 0;
static uint8_t stepIn = 3;
static uint16_t timeAt = 23 * 60;
static bool skipMode = false, seeked = false;
static uint32_t fullAskedAt = 0, chargeAt = 0;
static uint32_t tabAt = 0, toastAt = 0, titleAt = 0;
static char toast[40] = "";
static bool marquee = false;

static const uint16_t STEPS[] = {5, 10, 15, 30, 45, 60, 90, 120, 180, 240, 360, 480};
static const uint16_t SLEEPS[] = {15, 30, 60, 120, 300, 600};
static const char *const TAB_NAMES[] = {"Lampen", "Apparaten", "Muziek", "Huis", "Meldingen", "Uitleg"};
static const uint8_t SET_ROWS = 7;

// ── tekenhulp ────────────────────────────────────────────
#define F_BOLD u8g2_font_helvB08_tf
#define F_TEXT u8g2_font_helvR08_tf
#define F_BIG  u8g2_font_helvB18_tr
#define F_LIST u8g2_font_helvB12_tf
#define F_LIST2 u8g2_font_helvB10_tf

static u8g2_t *g = nullptr;

static int width(const uint8_t *font, const char *s) {
  u8g2_SetFont(g, font);
  return u8g2_GetUTF8Width(g, s);
}
static void color(uint8_t c) { u8g2_SetDrawColor(g, c); }
static void box(int x, int y, int w, int h) { u8g2_DrawBox(g, x, y, w, h); }
static void dots(int y) { for (int x = 0; x < 128; x += 2) u8g2_DrawPixel(g, x, y); }

static int text(const uint8_t *font, int x, int y, const char *s) {
  u8g2_SetFont(g, font);
  return x + u8g2_DrawUTF8(g, x, y, s);
}
static int textRight(const uint8_t *font, int x, int y, const char *s) {
  int left = x - width(font, s);
  text(font, left, y, s);
  return left;
}
static void textCenter(const uint8_t *font, int y, const char *s) { text(font, (128 - width(font, s)) / 2, y, s); }

// Past de tekst niet, dan inkorten met "..". Knipt nooit midden in een teken.
static void textFit(const uint8_t *font, int x, int y, const char *s, int maxW) {
  if (width(font, s) <= maxW) { text(font, x, y, s); return; }
  char buf[100];
  strlcpy(buf, s, sizeof(buf) - 2);
  size_t n = strlen(buf);
  while (n) {
    do n--; while (n && ((uint8_t)buf[n] & 0xC0) == 0x80);
    strcpy(buf + n, "..");
    if (width(font, buf) <= maxW) break;
  }
  text(font, x, y, buf);
}

// 7x7 pictogrammen, één byte per regel
static const uint8_t IC_LAMP[] = {28, 34, 34, 34, 28, 28, 8};
static const uint8_t IC_PLUG[] = {34, 34, 127, 127, 62, 28, 8};
static const uint8_t IC_NOTE[] = {12, 10, 10, 8, 56, 120, 48};
static const uint8_t IC_HOUSE[] = {8, 20, 34, 65, 34, 42, 62};
static const uint8_t IC_BELL[] = {8, 28, 62, 62, 62, 127, 8};
static const uint8_t IC_HELP[] = {28, 34, 2, 12, 8, 0, 8};
static const uint8_t IC_CLOCK[] = {28, 42, 73, 77, 65, 34, 28};
static const uint8_t IC_SPEAKER[] = {4, 12, 60, 60, 60, 12, 4};
static const uint8_t IC_CROSS[] = {65, 34, 20, 8, 20, 34, 65};
static const uint8_t IC_BOLT[] = {4, 8, 24, 62, 12, 8, 16};
static const uint8_t *const TAB_ICONS[] = {IC_LAMP, IC_PLUG, IC_NOTE, IC_HOUSE, IC_BELL, IC_HELP};

static void icon(const uint8_t *ic, int x, int y) {
  for (int j = 0; j < 7; j++)
    for (int i = 0; i < 7; i++)
      if (ic[j] >> (6 - i) & 1) u8g2_DrawPixel(g, x + i, y + j);
}
// Wifi-logo van 9x7 met 1 tot 3 golven; van de ontbrekende golven blijven stippen staan
static void wifiIcon(int x, int y, uint8_t bars) {
  u8g2_DrawHLine(g, x + 3, y + 5, 3);
  u8g2_DrawPixel(g, x + 4, y + 6);
  u8g2_DrawPixel(g, x + 2, y + 3);
  u8g2_DrawPixel(g, x + 6, y + 3);
  if (bars >= 2) u8g2_DrawHLine(g, x + 3, y + 2, 3);
  if (bars >= 3) {
    u8g2_DrawHLine(g, x + 2, y - 1, 5);
    u8g2_DrawPixel(g, x + 1, y);
    u8g2_DrawPixel(g, x + 7, y);
  }
  u8g2_DrawPixel(g, x, y + 1);
  u8g2_DrawPixel(g, x + 8, y + 1);
}
static void arrowH(int x, int y, bool right) {
  for (int i = 0; i < 4; i++) u8g2_DrawVLine(g, right ? x + 3 - i : x + i, y + 3 - i, 2 * i + 1);
}
static void arrowV(int x, int y, bool down) {
  for (int i = 0; i < 4; i++) u8g2_DrawHLine(g, x + 3 - i, down ? y + 3 - i : y + i, 2 * i + 1);
}
static void header(const char *left, const char *right) {
  color(1); u8g2_DrawRBox(g, 0, 0, 128, 12, 1);
  color(0);
  int r = textRight(F_TEXT, 124, 10, right);
  textFit(F_BOLD, 4, 10, left, r - 8);
  color(1);
}
// Vol = de stand is zeker. Open knopje = nog niet bevestigd (net wakker, of via Bluetooth).
static void toggle(int x, int y, bool on, bool sure, uint8_t fg) {
  color(fg);
  if (on && sure) {
    u8g2_DrawRBox(g, x, y, 19, 9, 1);
    color(1 - fg);
    u8g2_DrawRBox(g, x + 11, y + 2, 6, 5, 1);
    color(fg);
    return;
  }
  u8g2_DrawRFrame(g, x, y, 19, 9, 1);
  if (sure) u8g2_DrawRBox(g, x + 2, y + 2, 6, 5, 1);
  else u8g2_DrawFrame(g, on ? x + 11 : x + 2, y + 2, 6, 5);
}
// Onderweg: staat meteen op de nieuwe stand en knippert tot hij bevestigd is.
static void deviceToggle(uint8_t i, int x, int y, uint8_t fg) {
  int target = actTarget(i);
  if (target >= 0) toggle(x, y, target, millis() / 160 % 2, fg);
  else toggle(x, y, devices[i].on, devices[i].fresh, fg);
}
static void bar(int x, int y, int w, int h, int pct) {
  u8g2_DrawFrame(g, x, y, w, h);
  box(x, y, w * pct / 100, h);
}

static const char *lampName(uint8_t i) { return devices[i].name[0] ? devices[i].name : devices[i].entityId; }

static void number(char *out, size_t n, float v, int decimals, const char *unit) {
  if (isnan(v)) { strlcpy(out, "--", n); return; }
  snprintf(out, n, "%.*f%s", decimals, v, unit);
  if (char *p = strchr(out, '.')) *p = ',';
}
static const char *splitMinutes(char *out, size_t n, int m) {
  if (m < 60) { snprintf(out, n, "%d", m); return "min"; }
  snprintf(out, n, "%d:%02d", m / 60, m % 60);
  return "uur";
}

// ── welke tabbladen zijn er? ─────────────────────────────
// Wat op de webpagina is aangevinkt staat er altijd, ook als er nog niets op te zien is.
static bool isDevice(uint8_t i) { return devices[i].group == GROUP_DEVICE; }
static bool anyOf(bool device) {
  for (uint8_t i = 0; i < deviceCount; i++) if (isDevice(i) == device) return true;
  return false;
}
static bool tabVisible(Tab t) {
  switch (t) {
    case TAB_LAMPS:                                // er blijft altijd minstens een pagina over
      return options.tabLamps || !(options.tabDevices || options.tabHelp ||
             (options.ha && (options.tabMedia || options.tabHouse || options.tabNotify)));
    case TAB_DEVICES: return options.tabDevices;
    case TAB_MEDIA:   return options.ha && options.tabMedia;
    case TAB_HOUSE:   return options.ha && options.tabHouse;
    case TAB_NOTIFY:  return options.ha && options.tabNotify;
    case TAB_HELP:   return options.tabHelp;
    default:         return true;
  }
}
static bool onList() { return tab == TAB_LAMPS || tab == TAB_DEVICES; }
static bool hasRow() { return onList() && anyOf(tab == TAB_DEVICES); }   // staat er iets om te kiezen?
// Kiest op dit tabblad de vorige keuze, of anders de eerste.
static void pick() {
  if (!onList()) return;
  bool device = tab == TAB_DEVICES;
  selected = chosen[device];
  if (selected < deviceCount && isDevice(selected) == device) return;
  selected = 0;
  for (uint8_t i = 0; i < deviceCount; i++) if (isDevice(i) == device) { selected = i; break; }
}
static void move(int dir) {
  for (int i = selected + dir; dir && i >= 0 && i < deviceCount; i += dir)
    if (isDevice(i) == (tab == TAB_DEVICES)) {
      selected = chosen[tab == TAB_DEVICES] = i;
      titleAt = millis();
      return;
    }
}
static void goTab(int dir) {
  int t = tab;
  do t = (t + dir + TAB_COUNT) % TAB_COUNT; while (!tabVisible((Tab)t));
  tab = (Tab)t;
  tabAt = titleAt = millis();
  helpTop = 0;
  pick();
}

// ── onderdelen van het scherm ────────────────────────────
static void drawTop() {
  uint32_t now = millis();
  int x = 0;
  bool named = tabAt && now - tabAt < 1500;        // net gewisseld: naam van de pagina, anders de klok
  int count = 0;
  for (int t = 0; t < TAB_COUNT; t++) count += tabVisible((Tab)t);
  int step = count > 5 ? 11 : 13;                  // zes pagina's: iets dichter op elkaar, dan past de klok
  bool room = count * step + 4 < (rt.charging ? 104 : 111) - width(F_BOLD, TAB_NAMES[tab]);
  for (int t = 0; t < TAB_COUNT; t++) {
    if (!tabVisible((Tab)t) || (named && !room && t != tab)) continue;   // te vol: even alleen dit tabblad
    if (t == tab) { u8g2_DrawRBox(g, x, 0, 13, 11, 1); color(0); }
    icon(TAB_ICONS[t], x + 3, 2);
    color(1);
    if (t == TAB_NOTIFY && t != tab && infoNotify.valid) box(x + 10, 1, 2, 2);
    x += step;
  }
  if (step < 13) x += 2;                           // het blokje van het laatste icoon steekt uit
  // accu; bij bijna leeg knippert hij
  int right = 111;
  if (rt.charging) {                               // bliksem, en het vullen loopt op
    int from = 9 * rt.batPct / 100;
    u8g2_DrawRFrame(g, 113, 2, 13, 7, 1);
    u8g2_DrawVLine(g, 126, 4, 3);
    box(115, 4, max(1, from + (int)(now / 400 % (10 - min(from, 9)))), 3);
    icon(IC_BOLT, 105, 2);
    right = 104;
  } else if (rt.batPct >= 15 || now / 500 % 2) {
    u8g2_DrawRFrame(g, 113, 2, 13, 7, 1);
    u8g2_DrawVLine(g, 126, 4, 3);
    box(115, 4, max(1, 9 * rt.batPct / 100), 3);
  }
  if (named) {
    textRight(F_BOLD, right, 9, TAB_NAMES[tab]);
  } else {
    char buf[8] = "--:--";
    int m = clockMinutes();
    if (m >= 0) snprintf(buf, sizeof(buf), "%02d:%02d", m / 60, m % 60);
    int left = right - width(F_TEXT, buf);
    if (left - 11 >= x) text(F_TEXT, left, 9, buf);
    else left = right;                             // te veel tabbladen: dan zonder klok
    int sx = left - 11;
    if (rt.linked) wifiIcon(sx, 2, rt.wifiBars);
    else if (rt.connecting) {
      int k = now / 200 % 3;
      for (int i = 0; i < 3; i++) {
        if (i == k) box(sx + i * 4, 4, 2, 2);
        else u8g2_DrawPixel(g, sx + i * 4, 5);
      }
    } else if (wlanHomeMissing() && options.ble) textRight(F_BOLD, left - 2, 9, "BT");   // geen wifi: Bluetooth
    else if (rt.wifiBars && now / 700 % 2) wifiIcon(sx, 2, rt.wifiBars);   // wel wifi, geen Home Assistant
    else icon(IC_CROSS, sx + 1, 2);
  }
  dots(12);
}

// Naam in een lijst. Past hij niet, dan loopt hij bij de gekozen regel langs.
static void rowName(const uint8_t *font, int y, int top, int h, const char *s, int maxW, bool scroll) {
  int w = width(font, s);
  if (w <= maxW || !scroll) { textFit(font, 5, y, s, maxW); return; }
  marquee = true;
  uint32_t cycle = (w + 20) * 45 + 1200, t = (millis() - titleAt) % cycle;
  int off = t < 1200 ? 0 : (t - 1200) / 45;
  u8g2_SetClipWindow(g, 5, top, 5 + maxW, top + h);
  text(font, 5 - off, y, s);
  text(font, 5 - off + w + 20, y, s);
  u8g2_SetMaxClipWindow(g);
}

static void drawEmpty(const char *title, const char *l1, const char *l2) {
  textCenter(F_BOLD, 28, title);
  textCenter(F_TEXT, 42, l1);
  textCenter(F_TEXT, 53, l2);
}
// Pagina uit Home Assistant waar nog niets voor binnen is.
static void drawNoHa(const char *title, const char *how) {
  if (rt.linked) drawEmpty(title, how, "Home Assistant");
  else drawEmpty("Nog geen gegevens", "Wacht op", "Home Assistant");
}

static void drawList() {
  if (!hasRow()) {
    drawEmpty(tab == TAB_DEVICES ? "Nog geen apparaten" : "Nog geen lampen", "Voeg ze toe op de", "webpagina");
    return;
  }
  uint8_t list[MAX_DEVICES];
  int n = 0, at = 0;
  for (uint8_t i = 0; i < deviceCount; i++) {
    if (isDevice(i) != (tab == TAB_DEVICES)) continue;
    if (i == selected) at = n;
    list[n++] = i;
  }
  bool big = powerBigText();
  int rows = big ? 2 : 3, rowH = big ? 25 : 17;
  int start = constrain(at - (big ? 0 : 1), 0, max(0, n - rows));
  for (int r = 0; r < rows && start + r < n; r++) {
    int i = list[start + r], y = 14 + r * rowH;
    const DeviceInfo &d = devices[i];
    uint8_t fg = 1;
    if (i == selected) { color(1); u8g2_DrawRBox(g, 0, y, 124, rowH - 1, 1); fg = 0; }
    color(fg);
    int right = 98, ty = big ? y + 18 : y + 12, sy = big ? y + 8 : y + 4;
    if (devicesKind(d.entityId) == Kind::Matter) {
      right = textRight(F_TEXT, 120, ty - (big ? 1 : 0), actPending(i) ? "..." : "knop") - 3;
    } else if (!d.known && d.fresh && actTarget(i) < 0) {
      right = textRight(F_TEXT, 120, ty - (big ? 1 : 0), "weg") - 3;   // niet bereikbaar
    } else {
      deviceToggle(i, 101, sy, fg);
      if (d.timerAt && d.on) { icon(IC_CLOCK, 90, sy + 1); right = 87; }
      else if (d.on && d.dimmable && d.bright && !big) {
        char b[8];
        snprintf(b, sizeof(b), "%u%%", d.bright);
        right = textRight(F_TEXT, 98, ty, b) - 3;
      }
    }
    const uint8_t *font = F_BOLD;
    if (big) font = width(F_LIST, lampName(i)) <= right - 5 ? F_LIST : F_LIST2;
    rowName(font, ty, y, rowH - 1, lampName(i), right - 5, i == selected);
    color(1);
  }
  if (n > rows) box(126, 14 + at * 42 / (n - 1), 2, 8);
}

static LampPage lampPage = LP_SWITCH;             // de gekozen pagina zelf; het volgnummer kan verschuiven
static uint8_t lampPages(uint8_t dev, LampPage *out) {
  const DeviceInfo &d = devices[dev];
  uint8_t n = 0;
  out[n++] = LP_SWITCH;
  if (d.dimmable) out[n++] = LP_DIM;
  if (options.timers && actCanTimer(dev)) {
    out[n++] = LP_IN;
    out[n++] = LP_AT;
  }
  lampItem = 0;                                    // pagina bestaat niet meer: terug naar aan/uit
  for (uint8_t i = 0; i < n; i++) if (out[i] == lampPage) lampItem = i;
  return n;
}
static void hintLR(const char *t) {
  arrowH(1, 55, false);
  arrowH(8, 55, true);
  text(F_TEXT, 17, 62, t);
}
static void bigValue(const char *v, const char *unit) {
  int x = 117;
  if (*unit) x = textRight(F_TEXT, x, 34, unit) - 3;
  textRight(F_BIG, x, 34, v);
}
static int minutesLeft(const DeviceInfo &d) {
  uint32_t now = clockEpoch();
  return !now || d.timerAt <= now ? 1 : (d.timerAt - now + 59) / 60;
}

static void drawLamp() {
  const DeviceInfo &d = devices[selected];
  LampPage pages[LP_MAX];
  uint8_t n = lampPages(selected, pages);
  header(lampName(selected), actPending(selected) ? "..." : pages[lampItem] == LP_SWITCH ? "" : d.on ? "aan" : "uit");
  char v[16];
  if (pages[lampItem] == LP_SWITCH) {
    int target = actTarget(selected);
    bool on = target >= 0 ? target : d.on;
    if (devicesKind(d.entityId) == Kind::Matter) {
      text(F_TEXT, 1, 34, "Matter-knop");
      textRight(F_TEXT, 117, 62, "OK drukken");
    } else {
      bool gone = !d.known && d.fresh && target < 0;
      text(F_TEXT, 1, 28, gone ? "Niet" : target >= 0 ? "Wordt" : "Staat nu");
      if (gone) text(F_TEXT, 1, 39, "bereikbaar");
      else if (target < 0 || millis() / 160 % 2) textRight(F_BIG, 117, 38, on ? "AAN" : "UIT");
      textRight(F_BOLD, 117, 62, target >= 0 ? "even wachten" : d.on ? "OK = uit" : "OK = aan");
      if (d.dimmable) hintLR("dim");
    }
  } else if (pages[lampItem] == LP_DIM) {
    text(F_TEXT, 1, 28, "Helderheid");
    if (d.bright) snprintf(v, sizeof(v), "%u%%", d.bright);
    else strcpy(v, "--");
    bigValue(v, "");
    u8g2_DrawRFrame(g, 1, 41, 115, 7, 1);
    box(3, 43, 111 * d.bright / 100, 3);
    hintLR("dimmen");
    textRight(F_TEXT, 117, 62, d.on ? "OK uit" : "OK aan");
  } else if (d.timerAt) {
    text(F_TEXT, 1, 28, "Gaat uit");
    text(F_TEXT, 1, 39, "over");
    const char *u = splitMinutes(v, sizeof(v), minutesLeft(d));
    bigValue(v, u);
    textRight(F_TEXT, 117, 62, "OK stop timer");
  } else {
    bool in = pages[lampItem] == LP_IN;
    text(F_TEXT, 1, 28, in ? "Uit over" : "Uit om");
    const char *u = "";
    if (in) u = splitMinutes(v, sizeof(v), STEPS[stepIn]);
    else snprintf(v, sizeof(v), "%02u:%02u", timeAt / 60, timeAt % 60);
    bigValue(v, u);
    hintLR("tijd");
    textRight(F_TEXT, 117, 62, "OK start");
  }
  for (int i = 0; n > 1 && i < n; i++) {
    if (i == lampItem) box(123, 20 + i * 9, 5, 5);
    else u8g2_DrawFrame(g, 124, 21 + i * 9, 3, 3);
  }
}

static void drawMedia() {
  if (!infoMedia.valid) { drawNoHa("Nog geen speler", "Kies hem in"); return; }
  if (!infoMedia.active) {
    textCenter(F_BOLD, 32, "Er speelt niets");
    textCenter(F_TEXT, 62, "OK = afspelen");
    return;
  }
  const char *title = infoMedia.title[0] ? infoMedia.title : "Muziek";
  int w = width(F_BOLD, title), off = 0;
  if (w > 126) {                                  // lange titel loopt langs
    marquee = true;
    uint32_t cycle = (w + 24) * 45 + 1500, t = (millis() - titleAt) % cycle;
    off = t < 1500 ? 0 : (t - 1500) / 45;
    text(F_BOLD, 1 - off + w + 24, 25, title);
  }
  text(F_BOLD, 1 - off, 25, title);
  textFit(F_TEXT, 1, 37, infoMedia.artist, 126);
  if (skipMode) {
    char b[16];
    int s = abs(actSeeking());
    if (s) snprintf(b, sizeof(b), "%c %d:%02d", actSeeking() < 0 ? '-' : '+', s / 60, s % 60);
    textCenter(s ? F_BOLD : F_TEXT, 48, s ? b : "vasthouden = spoelen");
  } else if (infoMedia.volume >= 0) {
    icon(IC_SPEAKER, 1, 42);
    char b[8];
    snprintf(b, sizeof(b), "%d%%", infoMedia.volume);
    textRight(F_TEXT, 127, 49, b);
    bar(12, 43, 88, 5, infoMedia.volume);
  } else {
    icon(IC_SPEAKER, 1, 42);
    arrowV(13, 43, false);
    arrowV(23, 43, true);
    text(F_TEXT, 34, 49, "volume");
  }
  if (skipMode) {
    u8g2_DrawRBox(g, 0, 52, 128, 12, 1);
    color(0);
    arrowH(3, 54, false);
    text(F_TEXT, 10, 62, "vorige");
    textRight(F_TEXT, 117, 62, "volgende");
    arrowH(121, 54, true);
    color(1);
  } else {
    text(F_TEXT, 1, 62, infoMedia.playing ? "OK pauze" : "OK speel");
    textRight(F_TEXT, 127, 62, "vast: nummers");
  }
}

static void cell(int i, const char *label, const char *value) {
  int x = i % 2 * 66 + 1, y = 14 + i / 2 * 26;
  text(F_TEXT, x, y + 9, label);
  textFit(F_BOLD, x, y + 21, value, 61);
}
static void drawHouse() {
  if (!infoEnergy.valid && !infoClimate.valid) { drawNoHa("Nog geen sensoren", "Kies ze in"); return; }
  char v[24];
  number(v, sizeof(v), infoEnergy.powerW, 0, " W");
  cell(0, "Stroom nu", v);
  number(v, sizeof(v), infoEnergy.todayKwh, 1, " kWh");
  cell(1, "Vandaag", v);
  number(v, sizeof(v), infoClimate.tempIn, 1, "°");
  if (!isnan(infoClimate.humidity)) snprintf(v + strlen(v), sizeof(v) - strlen(v), " %.0f%%", infoClimate.humidity);
  cell(2, "Binnen", v);
  number(v, sizeof(v), infoClimate.tempOut, 1, "°");
  cell(3, "Buiten", v);
  for (int y = 14; y < 64; y += 2) u8g2_DrawPixel(g, 63, y);
  dots(38);
}

static void drawNotify() {
  if (!infoNotify.valid) { textCenter(F_BOLD, 40, "Geen meldingen"); return; }
  textFit(F_BOLD, 1, 25, infoNotify.title, 126);
  // bericht over twee regels, afbreken op een spatie
  char line[100];
  strlcpy(line, infoNotify.msg, sizeof(line));
  if (width(F_TEXT, line) <= 126) text(F_TEXT, 1, 37, line);
  else {
    char *cut = nullptr;
    for (char *p = strchr(line, ' '); p; p = strchr(p + 1, ' ')) {
      *p = '\0';
      bool fits = width(F_TEXT, line) <= 126;
      *p = ' ';
      if (!fits) break;
      cut = p;
    }
    if (cut) {
      *cut = '\0';
      text(F_TEXT, 1, 37, line);
      textFit(F_TEXT, 1, 48, cut + 1, 126);
    } else textFit(F_TEXT, 1, 37, line, 126);
  }
  text(F_TEXT, 1, 62, "OK = gelezen");
}

static const char *const HELP[][2] = {
  {"", "lamp kiezen"}, {"OK", "aan of uit"}, {"OK vast", "menu, dimmen"},
  {"", "andere pagina"}, {"F1-F4", "vaste lamp"}, {"F3+F4", "instellingen"}, {"F1+F2", "wifi koppelen"},
};
static const uint8_t HELP_ROWS = sizeof(HELP) / sizeof(HELP[0]);

static void drawHelp() {
  for (int r = 0; r < 4 && helpTop + r < HELP_ROWS; r++) {
    int i = helpTop + r, y = 25 + r * 12;
    if (i == 0) { arrowV(1, y - 7, false); arrowV(10, y - 7, true); }
    else if (i == 3) { arrowH(3, y - 7, false); arrowH(10, y - 7, true); }
    else text(F_BOLD, 1, y, HELP[i][0]);
    text(F_TEXT, 47, y, HELP[i][1]);
  }
  box(126, 14 + helpTop * 42 / (HELP_ROWS - 4), 2, 8);
}

static void drawSettings() {
  header("Instellingen", FW_VERSION);
  int start = constrain((int)setItem - 1, 0, SET_ROWS - 3);
  for (int r = 0; r < 3; r++) {
    int i = start + r, y = 14 + r * 17;
    uint8_t fg = 1;
    if (i == setItem) { u8g2_DrawRBox(g, 0, y, 124, 16, 1); fg = 0; }
    color(fg);
    char v[24] = "";
    const char *label = "";
    switch (i) {
      case 0:
        label = "Accu";
        if (rt.vbat < 2.5f) strlcpy(v, "geen accu", sizeof(v));
        else snprintf(v, sizeof(v), rt.charging ? "laadt  %u%%" : "%u%%", rt.batPct);
        break;
      case 1: {
        label = "Slaap na";
        uint16_t s = powerTimeoutSeconds();
        snprintf(v, sizeof(v), s < 60 ? "%u sec" : "%u min", s < 60 ? s : s / 60);
        break;
      }
      case 2: label = "Altijd aan"; toggle(101, y + 4, powerAlwaysOn(), true, fg); break;
      case 3: label = "Grote letters"; toggle(101, y + 4, powerBigText(), true, fg); break;
      case 4: label = "IP"; strlcpy(v, wlanConnected() ? wlanIp().c_str() : "geen wifi", sizeof(v)); break;
      case 5: label = "Accu vol"; number(v, sizeof(v), rt.vbat, 2, " V"); break;
      case 6: label = "Webcode"; strlcpy(v, settings.code.c_str(), sizeof(v)); break;
    }
    text(F_BOLD, 5, y + 12, label);
    if (v[0]) textRight(F_TEXT, 120, y + 12, v);
    color(1);
  }
  box(126, 14 + setItem * 42 / (SET_ROWS - 1), 2, 8);
}

// Koppelen: QR-code waarmee een telefoon meteen verbinding maakt met het instelnetwerk.
static void drawSetup() {
  if (wlanApClients()) {
    header("Verbonden", "");
    text(F_TEXT, 2, 27, "Kies op je telefoon");
    text(F_TEXT, 2, 38, "jouw wifi. Geen pagina?");
    text(F_TEXT, 2, 49, "Open in de browser:");
    text(F_BOLD, 2, 62, wlanApIp().c_str());
    return;
  }
  static uint8_t qr[qrcodegen_BUFFER_LEN_FOR_VERSION(4)];
  static char made[96] = "";
  char want[96];
  snprintf(want, sizeof(want), "WIFI:T:WPA;S:%s;P:%s;;", wlanApSsid().c_str(), settings.code.c_str());
  if (strcmp(want, made)) {
    uint8_t tmp[qrcodegen_BUFFER_LEN_FOR_VERSION(4)];
    if (!qrcodegen_encodeText(want, tmp, qr, qrcodegen_Ecc_LOW, 1, 3, qrcodegen_Mask_AUTO, true)) return;
    strlcpy(made, want, sizeof(made));
  }
  int size = qrcodegen_getSize(qr), m = (64 - size * 2) / 2;
  box(0, 0, 64, 64);
  color(0);
  for (int y = 0; y < size; y++)
    for (int x = 0; x < size; x++)
      if (qrcodegen_getModule(qr, x, y)) box(m + x * 2, m + y * 2, 2, 2);
  color(1);
  text(F_BOLD, 69, 11, "Scan met");
  text(F_BOLD, 69, 22, "je telefoon");
  text(F_TEXT, 69, 37, "of code:");
  char half[5] = "";
  strlcpy(half, settings.code.c_str(), sizeof(half));
  text(F_BOLD, 69, 49, half);
  if (settings.code.length() > 4) text(F_BOLD, 69, 60, settings.code.c_str() + 4);
}

static bool chargeShown() { return chargeAt && rt.charging && millis() - chargeAt < 5000; }

static void drawCharging() {
  textCenter(F_BOLD, 11, "Aan het opladen");
  u8g2_DrawRFrame(g, 6, 22, 54, 30, 3);
  u8g2_DrawRFrame(g, 7, 23, 52, 28, 2);
  box(60, 31, 4, 12);
  int from = 46 * rt.batPct / 100, room = 46 - from;
  int fill = max(3, from + (room ? (int)(millis() / 60 % (room + 8)) : 0));
  box(10, 26, min(fill, 46), 22);
  char v[8];
  snprintf(v, sizeof(v), "%u%%", rt.batPct);
  textRight(F_BIG, 126, 46, v);
}

// Heeft OK vasthouden hier een functie?
static bool holdWorks() {
  if (rt.setupMode) return false;
  if (view != VIEW_TABS) return true;
  return hasRow() || (tab == TAB_MEDIA && infoMedia.active && !skipMode);
}

static void strip() {
  color(0); box(0, 47, 128, 17);
  color(1); u8g2_DrawRBox(g, 0, 50, 128, 14, 1);
}
static void drawOverlay() {
  uint32_t held = holdWorks() ? hwKeyHeldMs(KEY_OK) : 0;
  if (held > 220) {                                // laat zien dat vasthouden iets doet
    strip();
    color(0);
    textCenter(F_BOLD, 60, view == VIEW_TABS ? "Blijf vasthouden" : "Terug...");
    box(2, 62, 124 * min<uint32_t>(held, KeyLogic::LONG_MS) / KeyLogic::LONG_MS, 1);
    color(1);
  } else if (toast[0] && millis() - toastAt < 2000) {
    strip();
    color(0);
    if (width(F_BOLD, toast) <= 122) textCenter(F_BOLD, 61, toast);
    else textFit(F_TEXT, 3, 61, toast, 122);
    color(1);
  }
}

// ── publiek ──────────────────────────────────────────────
void uiBegin() {
  g = oled ? oled->getU8g2() : nullptr;
  view = VIEW_TABS;
  tab = TAB_LAMPS;
  if (!tabVisible(tab)) goTab(1);
  tabAt = 0;
  pick();
  titleAt = millis();
}

void uiToast(const char *t) {
  strlcpy(toast, t, sizeof(toast));
  toastAt = millis();
}

void uiShowCharging() { chargeAt = max<uint32_t>(1, millis()); }

void uiHintMore() {
  if (hintsShown >= 6) return;
  hintsShown++;
  uiToast("Houd OK vast: dimmen");
}

void uiDevicesChanged() {
  pick();
  if (view == VIEW_LAMP) view = VIEW_TABS;
}

void uiToggleSettings() {
  if (rt.setupMode) return;
  view = view == VIEW_SETTINGS ? VIEW_TABS : VIEW_SETTINGS;
  setItem = 0;
}

bool uiAnimating() {
  if (view != VIEW_SETTINGS && onList())           // knipperen zolang er een opdracht loopt
    for (uint8_t i = 0; i < deviceCount; i++) if (actTarget(i) >= 0) return true;
  return marquee || actSeeking() || chargeShown() || rt.connecting || hwKeyHeldMs(KEY_OK) > 150 || (toast[0] && millis() - toastAt < 2200);
}

void uiDraw() {
  if (!g) return;
  marquee = false;
  if (!tabVisible(tab)) goTab(1);
  if (view == VIEW_LAMP && selected >= deviceCount) view = VIEW_TABS;
  u8g2_ClearBuffer(g);
  u8g2_SetFontMode(g, 1);
  color(1);
  if (rt.setupMode) drawSetup();
  else if (chargeShown()) drawCharging();
  else if (view == VIEW_SETTINGS) drawSettings();
  else if (view == VIEW_LAMP) drawLamp();
  else {
    drawTop();
    switch (tab) {
      case TAB_LAMPS:
      case TAB_DEVICES: drawList(); break;
      case TAB_MEDIA:  drawMedia(); break;
      case TAB_HOUSE:  drawHouse(); break;
      case TAB_NOTIFY: drawNotify(); break;
      default:         drawHelp(); break;
    }
  }
  if (!rt.setupMode && !chargeShown()) drawOverlay();
  u8g2_SendBuffer(g);
}

void uiMessage(const char *l1, const char *l2) {
  if (!g) return;
  u8g2_ClearBuffer(g);
  u8g2_SetFontMode(g, 1);
  color(1);
  textCenter(F_BOLD, 29, l1);
  textCenter(F_TEXT, 44, l2);
  u8g2_SendBuffer(g);
}

// ── bediening ────────────────────────────────────────────
static void keySettings(int ud, int lr, bool ok, bool okLong) {
  if (okLong) { view = VIEW_TABS; return; }
  setItem = constrain((int)setItem + ud, 0, SET_ROWS - 1);
  if (!lr && !ok) return;
  if (setItem == 1) {
    const int n = sizeof(SLEEPS) / sizeof(SLEEPS[0]);
    int i = 0;
    while (i < n - 1 && SLEEPS[i] != powerTimeoutSeconds()) i++;
    powerSetTimeoutSeconds(SLEEPS[(i + (lr ? lr : 1) + n) % n]);
  } else if (setItem == 2) powerSetAlwaysOn(!powerAlwaysOn());
  else if (setItem == 3) powerSetBigText(!powerBigText());
  else if (setItem == 5 && ok && rt.charging) uiToast("Haal eerst USB eruit");
  else if (setItem == 5 && ok) {              // accu ijken: twee keer OK, tegen vergissen
    if (fullAskedAt && millis() - fullAskedAt < 4000) {
      fullAskedAt = 0;
      uiToast(powerSetBatteryFull(rt.vbat) ? "Dit is nu 100%" : "Eerst volladen");
    } else {
      fullAskedAt = millis();
      uiToast("Is hij vol? Weer OK");
    }
  }
}

static void keyLamp(int ud, int lr, bool ok, bool okLong, bool repeat) {
  if (okLong) { view = VIEW_TABS; return; }
  DeviceInfo &d = devices[selected];
  LampPage pages[LP_MAX];
  uint8_t n = lampPages(selected, pages);
  if (ud && !repeat) lampItem = constrain((int)lampItem + ud, 0, n - 1);
  LampPage p = lampPage = pages[lampItem];
  if (p == LP_SWITCH) {
    if (ok) actSwitch(selected, false);
    if (lr && d.dimmable) {                        // meteen door naar dimmen
      lampPage = LP_DIM;
      actDim(selected, lr * 5);
    }
    return;
  }
  if (p == LP_DIM) {
    if (lr) actDim(selected, lr * 5);
    if (ok) actSwitch(selected, false);
    return;
  }
  if (d.timerAt) {
    if (ok) actTimerStop(selected);
    return;
  }
  if (p == LP_IN) {
    stepIn = constrain((int)stepIn + lr, 0, (int)(sizeof(STEPS) / sizeof(STEPS[0])) - 1);
    if (ok) actTimerIn(selected, STEPS[stepIn]);
  } else {
    timeAt = (timeAt + lr * 15 + 1440) % 1440;
    if (ok) actTimerAt(selected, timeAt);
  }
}

static void keyTabs(int ud, int lr, bool ok, bool okLong, bool repeat) {
  if (!infoMedia.active) skipMode = false;         // speler gestopt: niet blijven hangen
  if (tab == TAB_MEDIA && skipMode) {
    if (ok || okLong) skipMode = false;
    else if (lr && repeat) {                       // vasthouden = spoelen, korte druk gaat via uiHandleKey
      seeked = true;
      actSeek(lr * 5);
    } else if (lr) seeked = false;
    return;
  }
  if (lr) {
    if (!repeat) goTab(lr);
    return;
  }
  switch (tab) {
    case TAB_LAMPS:
    case TAB_DEVICES:
      if (!hasRow()) return;
      move(ud);
      if (ok) actSwitch(selected, false);
      if (okLong) { view = VIEW_LAMP; lampPage = LP_SWITCH; }
      break;
    case TAB_MEDIA:
      if (ud && infoMedia.active) actVolume(-ud * 5);
      if (ok && infoMedia.valid) actMedia("media_play_pause");
      if (okLong && infoMedia.active) skipMode = true;
      break;
    case TAB_NOTIFY:
      if (ok && infoNotify.valid) {
        infoNotify.valid = false;
        haClearNotify();
        tab = TAB_LAMPS;
        if (!tabVisible(tab)) goTab(1);
        pick();
      }
      break;
    case TAB_HELP:
      helpTop = constrain((int)helpTop + ud, 0, HELP_ROWS - 4);
      break;
    default: break;
  }
}

void uiHandleKey(uint8_t key, Press type) {
  chargeAt = 0;                       // elke knop sluit het laadscherm en doet gewoon zijn werk
  if (rt.setupMode) return;
  int f = key == KEY_F1 ? 0 : key == KEY_F2 ? 1 : key == KEY_F3 ? 2 : key == KEY_F4 ? 3 : -1;
  if (f >= 0) {
    if (type != Press::Short && type != Press::Long) return;     // lang indrukken schakelt ook
    if (favorites[f] < 0 || favorites[f] >= deviceCount) {
      char msg[24];
      snprintf(msg, sizeof(msg), "F%d is nog leeg", f + 1);
      uiToast(msg);
    } else actSwitch(favorites[f], true);
    return;
  }
  if (view == VIEW_TABS && tab == TAB_MEDIA && skipMode && infoMedia.active && type == Press::Short &&
      (key == KEY_LEFT || key == KEY_RIGHT)) {     // pas bij loslaten: dan weten we dat het geen spoelen was
    if (!seeked) actMedia(key == KEY_RIGHT ? "media_next_track" : "media_previous_track");
    return;
  }
  bool move = type == Press::Down || type == Press::Repeat;
  int ud = !move ? 0 : key == KEY_DOWN ? 1 : key == KEY_UP ? -1 : 0;
  int lr = !move ? 0 : key == KEY_RIGHT ? 1 : key == KEY_LEFT ? -1 : 0;
  bool ok = key == KEY_OK && type == Press::Short, okLong = key == KEY_OK && type == Press::Long;
  if (!ud && !lr && !ok && !okLong) return;
  if (view == VIEW_SETTINGS) keySettings(ud, lr, ok, okLong);
  else if (view == VIEW_LAMP) keyLamp(ud, lr, ok, okLong, type == Press::Repeat);
  else keyTabs(ud, lr, ok, okLong, type == Press::Repeat);
}
