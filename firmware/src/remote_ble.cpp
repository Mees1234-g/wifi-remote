#include "remote_ble.h"
#include "remote_ble_script.h"
#include <Preferences.h>
#include <cstring>
#ifdef ESP_PLATFORM
#include <BLE.h>
#include <esp_random.h>
#else
uint32_t esp_random();
void fakeAdvertise(const uint8_t *data, size_t len);
#endif

static const uint32_t ON_AIR_MS = 1500;     // de Shelly luistert ongeveer een derde van de tijd
static uint32_t sendingSince = 0;
static bool started = false;

static void xtea(uint32_t v[2], const uint32_t k[4]) {
  uint32_t a = v[0], b = v[1], sum = 0;
  for (int i = 0; i < 32; i++) {
    a += (((b << 4) ^ (b >> 5)) + b) ^ (sum + k[sum & 3]);
    sum += 0x9E3779B9;
    b += (((a << 4) ^ (a >> 5)) + a) ^ (sum + k[sum >> 11 & 3]);
  }
  v[0] = a;
  v[1] = b;
}
static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static void put32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = v >> (24 - 8 * i); }

// Handtekening: CBC-MAC met XTEA over precies 16 bytes (vaste lengte).
void bleFrame(uint8_t out[BLE_FRAME], const uint32_t key[4], const uint8_t mac[6], bool light, uint8_t ch,
              BleAct act, uint16_t value, uint32_t counter) {
  out[0] = 0x56;
  out[1] = 1;
  memcpy(out + 2, mac + 3, 3);
  out[5] = (light ? 128 : 0) | (ch & 15) << 3 | (uint8_t)act;
  out[6] = value >> 8;
  out[7] = value;
  put32(out + 8, counter);
  uint32_t v[2] = {get32(out), get32(out + 4)};
  xtea(v, key);
  v[0] ^= counter;
  v[1] ^= (uint32_t)mac[0] << 24 | mac[1] << 16 | mac[2] << 8;
  xtea(v, key);
  put32(out + 12, v[0]);
  put32(out + 16, v[1]);
}

static Preferences bp;
static void loadKey(uint32_t key[4]) {
  bp.begin("ble", false);
  if (bp.getBytes("key", key, 16) != 16) {
    for (int i = 0; i < 4; i++) key[i] = esp_random();
    bp.putBytes("key", key, 16);
  }
  bp.end();
}
static uint32_t nextCounter() {
  bp.begin("ble", false);
  uint32_t n = bp.getUInt("n", 0) + 1;
  bp.putUInt("n", n);
  bp.end();
  return n;
}

void bleClear() {
  if (!bp.begin("ble", false)) return;
  bp.clear();
  bp.end();
}

bool bleBusy() { return sendingSince && millis() - sendingSince < ON_AIR_MS; }

bool bleSend(const char *mac12, bool light, uint8_t ch, BleAct act, uint16_t value) {
  if (bleBusy()) return false;
  uint8_t mac[6], data[4 + BLE_FRAME] = {3 + BLE_FRAME, 0xFF, 0xFF, 0xFF};    // fabrikantgegevens, nummer FFFF = eigen gebruik
  for (int i = 0; i < 6; i++) {
    char h[3] = {mac12[2 * i], mac12[2 * i + 1], 0};
    mac[i] = strtoul(h, nullptr, 16);
  }
  uint32_t key[4];
  loadKey(key);
  bleFrame(data + 4, key, mac, light, ch, act, value, nextCounter());
#ifdef ESP_PLATFORM
  if (!started) started = (bool)BLE.begin("Afstandsbediening");
  if (!started) return false;
  BLEAdvertising adv = BLE.getAdvertising();
  adv.stop();
  BLEAdvertisementData d;
  d.addRaw(data, sizeof(data));
  adv.setType(BLEAdvType::NonConnectable);
  adv.setInterval(30, 40);
  adv.setAdvertisementData(d);
  if (!adv.start()) return false;
#else
  fakeAdvertise(data, sizeof(data));
#endif
  sendingSince = max<uint32_t>(1, millis());
  return true;
}

void bleLoop() {
  if (!sendingSince || bleBusy()) return;
  sendingSince = 0;
#ifdef ESP_PLATFORM
  BLE.getAdvertising().stop();
#endif
}

void bleStop() {
#ifdef ESP_PLATFORM
  if (started) BLE.end();
#endif
  started = false;
}

std::string bleScript() {
  uint32_t key[4];
  loadKey(key);
  bp.begin("ble", true);
  uint32_t n = bp.getUInt("n", 0);
  bp.end();
  std::string s = BLE_SCRIPT, k;
  for (int i = 0; i < 4; i++) k += (i ? "," : "") + std::to_string((int32_t)key[i]);
  s.replace(s.find("@KEY@"), 5, k);
  s.replace(s.find("@LAST@"), 6, std::to_string(n));
  return s;
}
const char *bleScriptName() { return "afstandsbediening"; }
