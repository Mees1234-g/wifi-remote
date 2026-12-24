#include "remote_sleep.h"
#include "remote_hw.h"
#include <WiFi.h>
#include <esp_sleep.h>
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include <HWCDC.h>

// --- RTC-geheugen (overleeft deep sleep) ---
RTC_DATA_ATTR RtcCache rtcCache;

static const uint32_t RTC_MAGIC = 0xCA01;

// Knoppen-pinnen (uit remote_hw.cpp)
// Rijen: D10=GPIO9, D9=GPIO8, D8=GPIO7   (worden laag gehouden)
// Kolommen: D2=GPIO3, D1=GPIO2, D0=GPIO1 (wake-bronnen, pull-up)
static const gpio_num_t ROW_GPIOS[] = {GPIO_NUM_9, GPIO_NUM_8, GPIO_NUM_7};
static const gpio_num_t COL_GPIOS[] = {GPIO_NUM_3, GPIO_NUM_2, GPIO_NUM_1};

static uint32_t lastActivity = 0;
RTC_DATA_ATTR static bool retryPending = false;

bool sleepRetryPending() { return retryPending; }

void sleepBegin() {
  // Geef de pinnen na het ontwaken terug aan de gewone GPIO-controller.
  gpio_hold_dis(GPIO_NUM_44);
  gpio_deep_sleep_hold_dis();
  for (auto row : ROW_GPIOS) {
    rtc_gpio_hold_dis(row);
    rtc_gpio_deinit(row);
  }
  for (auto col : COL_GPIOS) rtc_gpio_deinit(col);
  lastActivity = millis();
}

void sleepResetIdle() {
  lastActivity = millis();
}

uint32_t sleepIdleMs() {
  return millis() - lastActivity;
}

bool sleepIsWakeFromSleep() {
  return (esp_sleep_get_wakeup_causes() & (1u << ESP_SLEEP_WAKEUP_EXT1)) != 0;
}

bool sleepHasCache() {
  return rtcCache.magic == RTC_MAGIC;
}

void sleepSaveWifi() {
  if (WiFi.status() != WL_CONNECTED) return;
  memcpy(rtcCache.wifiBssid, WiFi.BSSID(), 6);
  rtcCache.wifiChannel = WiFi.channel();
  rtcCache.magic = RTC_MAGIC;
}

void sleepSaveClock(const char *hhmm) {
  strncpy(rtcCache.clockStr, hhmm, 5);
  rtcCache.clockStr[5] = '\0';
}

void sleepSaveBattery(uint8_t pct, float v) {
  rtcCache.batPct = pct;
  rtcCache.batV = v;
}

void sleepSaveHa(const char *status, bool connected) {
  strncpy(rtcCache.haStatus, status, 23);
  rtcCache.haStatus[23] = '\0';
  rtcCache.haWasConnected = connected;
}

bool sleepUsbConnected() {
  // HWCDC: als de USB-C aangesloten is op een PC (niet alleen een lader),
  // dan is de CDC-verbinding actief.
  return Serial;  // HWCDC operator bool: true als USB CDC actief
}

void sleepEnter() {
  Serial.println("Ga slapen...");
  // Schakel de radio uit voordat de pinnen voor slaap worden ingesteld.
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);

  // Een ingedrukte knop mag het apparaat niet meteen weer wekken.
  // Zet alle rijen laag en controleer welke kolommen nog laag zijn.
  for (auto row : ROW_GPIOS) {
    gpio_set_level(row, 0);
    gpio_set_direction(row, GPIO_MODE_OUTPUT);
  }
  for (auto col : COL_GPIOS) {
    gpio_set_direction(col, GPIO_MODE_INPUT);
    gpio_pullup_en(col);
  }
  delay(5);
  uint64_t wakeMask = 0;
  retryPending = false;
  for (auto col : COL_GPIOS) {
    if (gpio_get_level(col)) wakeMask |= (1ULL << col);
    else retryPending = true;
  }

  // Display uit: DISP_EN (GPIO44) hoog -> Q1 AO3401A dicht -> 3V3 display uit
  gpio_num_t dispEn = GPIO_NUM_44;
  gpio_set_level(dispEn, 1);  // hoog = display uit
  gpio_set_direction(dispEn, GPIO_MODE_OUTPUT);
  gpio_hold_en(dispEn);
  gpio_deep_sleep_hold_en();

  // Rijen laag houden in deep sleep (zodat een knopdruk een kolom laag trekt)
  for (auto row : ROW_GPIOS) {
    rtc_gpio_init(row);
    rtc_gpio_set_direction(row, RTC_GPIO_MODE_OUTPUT_ONLY);
    rtc_gpio_set_level(row, 0);
    rtc_gpio_hold_en(row);
  }

  // Kolommen als wake-bronnen met pull-up
  for (auto col : COL_GPIOS) {
    rtc_gpio_init(col);
    rtc_gpio_set_direction(col, RTC_GPIO_MODE_INPUT_ONLY);
    rtc_gpio_pullup_en(col);
    rtc_gpio_pulldown_dis(col);
  }

  // ext1: wakker worden als een van de kolommen laag wordt
  if (wakeMask) {
    esp_err_t result = esp_sleep_enable_ext1_wakeup(wakeMask, ESP_EXT1_WAKEUP_ANY_LOW);
    if (result != ESP_OK) {
      Serial.printf("Wekknoppen instellen mislukt: %d\\n", result);
      retryPending = true;
    }
  }

  // Timer wake-up: elke 6 uur om accu-status te melden
  // Controleer een vastgehouden knop na 5 s opnieuw. Anders na 6 uur accu melden.
  esp_sleep_enable_timer_wakeup(retryPending ? 5000000ULL : 6ULL * 3600 * 1000000);

  delay(10);
  esp_deep_sleep_start();
  // Keert niet terug
}
