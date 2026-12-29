#include "remote_sleep.h"
#include "remote_hw.h"
#include <WiFi.h>
#include <esp_sleep.h>
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include <Wire.h>

// --- RTC-geheugen (overleeft deep sleep) ---
RTC_DATA_ATTR RtcCache rtcCache;

static const uint32_t RTC_MAGIC = 0xCA05;

// Knoppen-pinnen (uit remote_hw.cpp)
// Rijen: D10=GPIO9, D9=GPIO8, D8=GPIO7   (worden laag gehouden)
// Kolommen: D2=GPIO3, D1=GPIO2, D0=GPIO1 (wake-bronnen, pull-up)
static const gpio_num_t ROW_GPIOS[] = {GPIO_NUM_9, GPIO_NUM_8, GPIO_NUM_7};
static const gpio_num_t COL_GPIOS[] = {GPIO_NUM_3, GPIO_NUM_2, GPIO_NUM_1};

static uint32_t lastActivity = 0;
RTC_DATA_ATTR static bool retryPending = false;
RTC_DATA_ATTR static uint32_t retrySeconds = 5;
RTC_DATA_ATTR static uint32_t sleptSeconds = 0;

// Zo vaak kijkt hij in slaap heel even of hij aan de lader is gelegd.
static const uint32_t CHARGE_CHECK_S = 30;

bool sleepReportDue() { return sleptSeconds >= 6UL * 3600; }
void sleepReported() { sleptSeconds = 0; }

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
  // Zwak signaal: niet onthouden, dan zoekt hij de volgende keer het sterkste access point.
  if (WiFi.RSSI() < -72) {
    sleepForgetWifi();
    return;
  }
  memcpy(rtcCache.wifiBssid, WiFi.BSSID(), 6);
  rtcCache.wifiChannel = WiFi.channel();
  rtcCache.magic = RTC_MAGIC;
}

void sleepForgetWifi() { rtcCache.magic = 0; }

void sleepEnter() {
  Serial.println("Ga slapen...");
  hwKeysStop();
  // Schakel de radio uit voordat de pinnen voor slaap worden ingesteld.
  if (WiFi.getMode() != WIFI_OFF) {
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
  }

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

  // I2C loslaten, anders kan het display via de datalijnen stroom blijven trekken.
  Wire.end();
  pinMode(D4, INPUT);
  pinMode(D5, INPUT);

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
      Serial.printf("Wekknoppen instellen mislukt: %d\n", result);
      retryPending = true;
    }
  }

  // Blijft de knop ingedrukt (bv. onder een kussen), dan steeds langer wachten: 5 s tot 10 min.
  if (!retryPending) retrySeconds = 5;
  uint32_t seconds = retryPending ? retrySeconds : CHARGE_CHECK_S;
  sleptSeconds += seconds;
  if (retryPending) retrySeconds = min<uint32_t>(retrySeconds * 2, 600);
  esp_sleep_enable_timer_wakeup(seconds * 1000000ULL);

  delay(10);
  esp_deep_sleep_start();
  // Keert niet terug
}
