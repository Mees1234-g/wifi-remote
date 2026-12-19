#include "remote_hw.h"
#include <Wire.h>

// ---------- pinnen (zie README) ----------
static const uint8_t PIN_SDA     = D4;   // GPIO5
static const uint8_t PIN_SCL     = D5;   // GPIO6
static const uint8_t PIN_DISP_EN = D7;   // GPIO44, laag = display aan
static const uint8_t PIN_VBAT    = D3;   // GPIO4, VBAT / 2

static const uint8_t ROWS[3] = {D10, D9, D8};   // rij 0, 1, 2 (uitgangen)
static const uint8_t COLS[3] = {D2, D1, D0};    // kolom A, B, C (ingangen met pull-up)

static const char *const KEY_NAMES[KEY_COUNT] = {"F3", "Omlaag", "F4", "F1", "OK", "F2", "Links", "Omhoog", "Rechts"};
static const char *const KEY_IDS[KEY_COUNT]   = {"f3", "down", "f4", "f1", "ok", "f2", "left", "up", "right"};

// Spanningsdeler met twee gelijke weerstanden -> factor 2. Pas aan na meten met een multimeter.
static const float VBAT_FACTOR = 2.0f;
// Zo lang moet een knop vast worden gehouden voor een "lange druk".
static const uint32_t LONG_MS = 600;

// ---------- display ----------
U8G2 *oled = nullptr;
static uint8_t oledAddr = 0;
static const char *oledType = "geen";

const char *hwDisplayType() { return oledType; }

static void displayBegin() {
  pinMode(PIN_DISP_EN, OUTPUT);
  digitalWrite(PIN_DISP_EN, LOW);   // Q1 open -> 3V3 naar het display
  delay(100);
  Wire.begin(PIN_SDA, PIN_SCL, 400000);

  for (uint8_t a : {0x3C, 0x3D}) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) { oledAddr = a; break; }
  }
  if (!oledAddr) {
    Serial.println("Geen display gevonden op 0x3C/0x3D");
    return;
  }
  // U8G2_R2 = 180 graden gedraaid (zo staat het display in de behuizing).
  // Argumenten: rotatie, reset-pin (geen), SCL, SDA
  if (oledAddr == 0x3D) {
    oled = new U8G2_SSD1306_128X64_NONAME_F_HW_I2C(U8G2_R2, U8X8_PIN_NONE, PIN_SCL, PIN_SDA);
    oledType = "SSD1306";
  } else {
    oled = new U8G2_SH1106_128X64_NONAME_F_HW_I2C(U8G2_R2, U8X8_PIN_NONE, PIN_SCL, PIN_SDA);
    oledType = "SH1106";
  }
  oled->setI2CAddress(oledAddr << 1);
  oled->setBusClock(400000);
  oled->begin();
  Serial.printf("Display: %s op 0x%02X\n", oledType, oledAddr);
}

// ---------- knoppen ----------
// Alleen de actieve rij is een uitgang (laag); de andere rijen staan hoog-ohmig,
// zodat twee knoppen in dezelfde kolom nooit twee rijen kortsluiten.
static uint16_t scanMatrix() {
  uint16_t bits = 0;
  for (int r = 0; r < 3; r++) {
    pinMode(ROWS[r], OUTPUT);
    digitalWrite(ROWS[r], LOW);
    delayMicroseconds(30);
    for (int c = 0; c < 3; c++) {
      if (digitalRead(COLS[c]) == LOW) bits |= 1u << (r * 3 + c);
    }
    pinMode(ROWS[r], INPUT);
  }
  return bits;
}

static uint16_t stable = 0, lastRaw = 0;
static uint16_t longDone = 0, suppressed = 0;
static uint32_t tScan = 0;
static uint32_t downAt[KEY_COUNT];

static KeyEvent queue[8];
static uint8_t qHead = 0, qTail = 0;

static void push(uint8_t k, Press p) {
  uint8_t next = (qHead + 1) & 7;
  if (next == qTail) return;   // wachtrij vol
  queue[qHead] = {k, p};
  qHead = next;
}

static void updateKeys() {
  uint32_t now = millis();
  if (now - tScan < 10) return;
  tScan = now;

  uint16_t raw = scanMatrix();
  if (raw == lastRaw && raw != stable) {   // twee keer hetzelfde gelezen = ontdenderd
    uint16_t pressed  = raw & ~stable;
    uint16_t released = stable & ~raw;
    for (uint8_t i = 0; i < KEY_COUNT; i++) {
      uint16_t bit = 1u << i;
      if (pressed & bit) {
        downAt[i] = now;
        longDone &= ~bit;
      }
      if (released & bit) {
        if (!(suppressed & bit) && !(longDone & bit)) push(i, Press::Short);
        suppressed &= ~bit;
        longDone &= ~bit;
      }
    }
    stable = raw;
    // Meerdere knoppen tegelijk = toetscombinatie: dan geen losse knopgebeurtenissen.
    if (__builtin_popcount(stable) >= 2) suppressed |= stable;
  }
  lastRaw = raw;

  for (uint8_t i = 0; i < KEY_COUNT; i++) {
    uint16_t bit = 1u << i;
    if ((stable & bit) && !(longDone & bit) && !(suppressed & bit) && now - downAt[i] >= LONG_MS) {
      push(i, Press::Long);
      longDone |= bit;
    }
  }
}

bool hwPollKeys(KeyEvent &ev) {
  updateKeys();
  if (qTail == qHead) return false;
  ev = queue[qTail];
  qTail = (qTail + 1) & 7;
  return true;
}

uint16_t hwKeysDown() {
  updateKeys();
  return stable;
}

const char *keyName(uint8_t key) { return key < KEY_COUNT ? KEY_NAMES[key] : "?"; }
const char *keyId(uint8_t key) { return key < KEY_COUNT ? KEY_IDS[key] : "?"; }

// ---------- accu ----------
float hwBatteryVolts() {
  uint32_t mv = 0;
  for (int i = 0; i < 16; i++) mv += analogReadMilliVolts(PIN_VBAT);
  return (mv / 16.0f) * VBAT_FACTOR / 1000.0f;
}

// Ruwe ontlaadcurve van een 1-cel LiPo (rust, kamertemperatuur).
uint8_t hwBatteryPercent(float v) {
  static const float V[] = {3.30f, 3.50f, 3.60f, 3.70f, 3.80f, 3.90f, 4.00f, 4.10f, 4.20f};
  static const float P[] = {0, 5, 15, 30, 50, 65, 78, 90, 100};
  if (v <= V[0]) return 0;
  for (int i = 1; i < 9; i++) {
    if (v <= V[i]) return (uint8_t)(P[i - 1] + (v - V[i - 1]) / (V[i] - V[i - 1]) * (P[i] - P[i - 1]) + 0.5f);
  }
  return 100;
}

void hwBegin() {
  for (int r = 0; r < 3; r++) pinMode(ROWS[r], INPUT);
  for (int c = 0; c < 3; c++) pinMode(COLS[c], INPUT_PULLUP);
  displayBegin();
}
