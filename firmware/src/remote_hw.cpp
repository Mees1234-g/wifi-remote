#include "remote_hw.h"
#include <Wire.h>
#include <HWCDC.h>
#include "remote_power.h"

// ---------- pinnen (zie README) ----------
static const uint8_t PIN_SDA     = D4;   // GPIO5
static const uint8_t PIN_SCL     = D5;   // GPIO6
static const uint8_t PIN_DISP_EN = D7;   // GPIO44, laag = display aan
static const uint8_t PIN_VBAT    = D3;   // GPIO4, VBAT / 2

static const uint8_t ROWS[3] = {D10, D9, D8};   // rij 0, 1, 2 (uitgangen)
static const uint8_t COLS[3] = {D2, D1, D0};    // kolom A, B, C (ingangen met pull-up)

static const char *const KEY_NAMES[KEY_COUNT] = {"F3", "Omlaag", "F4", "F1", "OK", "F2", "Links", "Omhoog", "Rechts"};
static const char *const KEY_IDS[KEY_COUNT]   = {"f3", "down", "f4", "f1", "ok", "f2", "left", "up", "right"};


// ---------- display ----------
U8G2 *oled = nullptr;
static uint8_t oledAddr = 0;
static const char *oledType = "geen";

void hwDisplayBegin() {
  pinMode(PIN_DISP_EN, OUTPUT);
  digitalWrite(PIN_DISP_EN, LOW);   // Q1 open -> 3V3 naar het display
  delay(60);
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

// De knoppen worden in een eigen taak gelezen. Zo gaat er geen druk verloren
// als het verbinden met wifi of MQTT even duurt.
static KeyLogic logic;
static QueueHandle_t keyQueue = nullptr;
static SemaphoreHandle_t keyLock = nullptr;
static volatile bool keysRun = false, keysIdle = true;

static void feedKeys() {
  uint16_t raw = scanMatrix();
  xSemaphoreTake(keyLock, portMAX_DELAY);
  logic.feed(raw, millis(), [](KeyEvent ev) { xQueueSend(keyQueue, &ev, 0); });
  xSemaphoreGive(keyLock);
}

static void keyTask(void *) {
  while (keysRun) {
    feedKeys();
    vTaskDelay(pdMS_TO_TICKS(10));
  }
  keysIdle = true;
  vTaskDelete(nullptr);
}

void hwKeysBegin(bool fromSleep) {
  for (int r = 0; r < 3; r++) pinMode(ROWS[r], INPUT);
  for (int c = 0; c < 3; c++) pinMode(COLS[c], INPUT_PULLUP);
  keyQueue = xQueueCreate(16, sizeof(KeyEvent));
  keyLock = xSemaphoreCreateMutex();
  delay(1);
  if (fromSleep) {
    // De pijlen en OK maken hem alleen wakker; F1-F4 schakelen meteen.
    const uint16_t fkeys = (1u << KEY_F1) | (1u << KEY_F2) | (1u << KEY_F3) | (1u << KEY_F4);
    logic.ignore(scanMatrix() & ~fkeys);
    feedKeys();
    delay(10);
    feedKeys();
  }
  keysRun = true;
  keysIdle = false;
  xTaskCreatePinnedToCore(keyTask, "knoppen", 3072, nullptr, 3, nullptr, 1);
}

void hwKeysStop() {
  keysRun = false;
  for (int i = 0; i < 50 && !keysIdle; i++) delay(2);
}

bool hwPollKeys(KeyEvent &ev) { return keyQueue && xQueueReceive(keyQueue, &ev, 0) == pdTRUE; }

uint16_t hwKeysDown() { return logic.down(); }

uint32_t hwKeyHeldMs(uint8_t key) {
  xSemaphoreTake(keyLock, portMAX_DELAY);
  uint32_t ms = logic.heldMs(key, millis());
  xSemaphoreGive(keyLock);
  return ms;
}

const char *keyName(uint8_t key) { return key < KEY_COUNT ? KEY_NAMES[key] : "?"; }
const char *keyId(uint8_t key) { return key < KEY_COUNT ? KEY_IDS[key] : "?"; }

// ---------- lader ----------
// Het laadlampje van de XIAO hangt niet aan een pin. Daarom twee manieren:
//  1. USB van een computer: herkenbaar aan het dataverkeer, werkt altijd.
//  2. Gewone lader: alleen met de 5V-pin via 10k/20k op D6 (zie README). Zonder die
//     draad houdt de interne pull-down de pin laag en telt hij gewoon niet mee.
static const uint8_t PIN_VBUS = D6;   // GPIO43, op J4

bool hwVbusPin() {
  static bool ready = false;
  if (!ready) {
    pinMode(PIN_VBUS, INPUT_PULLDOWN);
    delay(2);
    ready = true;
  }
  return digitalRead(PIN_VBUS) == HIGH;
}

bool hwOnCharger() {
  static uint32_t lastSeen = 0;
  uint32_t now = millis();
  // Vlak na het opstarten meldt de USB-driver altijd even "verbonden".
  if ((now > 500 && HWCDC::isPlugged()) || hwVbusPin()) lastSeen = now ? now : 1;
  return lastSeen && now - lastSeen < 700;   // korte onderbrekingen van de USB-klok negeren
}

// ---------- accu ----------
float hwQuietVolts() {
  uint32_t mv = 0;
  for (int i = 0; i < 64; i++) mv += analogReadMilliVolts(PIN_VBAT);
  return mv / 64.0f * 2 / 1000.0f;
}

float hwBatteryVolts() {
  uint32_t mv = 0;
  for (int i = 0; i < 16; i++) mv += analogReadMilliVolts(PIN_VBAT);
  return (mv / 16.0f) * powerBatteryFactor() / 1000.0f;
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
