#include "remote_matter.h"
#include "remote_options.h"
#include "remote_ui.h"
#include "remote_wlan.h"
#include "qrcodegen.h"
#include <ArduinoJson.h>
#include <Matter.h>
#include <WiFi.h>
#include <Preferences.h>
#include <app/InteractionModelEngine.h>
#include <esp_random.h>

static const uint8_t BUTTONS = 4;
static MatterGenericSwitch buttons[BUTTONS];
static bool started = false;

// Loopt het apparaat vast tijdens het starten van Matter, dan zou hij eindeloos herstarten en
// was de webpagina onbereikbaar. Dit geheugen overleeft een crash: na twee keer gaat Matter uit.
RTC_NOINIT_ATTR static uint32_t crashMagic, crashes;
static const uint32_t CRASH_MAGIC = 0x4D415454;
static uint32_t startedAt = 0;

// Eigen koppelcode per apparaat, in plaats van de bekende testcode.
static uint32_t passcode() {
  Preferences p;
  p.begin("matter", false);
  uint32_t code = p.getUInt("code", 0);
  while (!code) {
    code = 1 + esp_random() % 99999998;
    bool same = true;
    for (uint32_t c = code, first = code % 10, i = 0; i < 8; i++, c /= 10) same &= c % 10 == first;
    if (same || code == 12345678 || code == 87654321) code = 0;      // verboden codes
  }
  p.putUInt("code", code);
  p.end();
  return code;
}

void matterLoop() {
  if (startedAt && millis() - startedAt > 5000) startedAt = crashes = 0;      // draait goed
  if (started || !options.matter || !wlanHome()) return;
  if (crashMagic != CRASH_MAGIC) crashMagic = CRASH_MAGIC, crashes = 0;
  if (crashes >= 2) {
    crashes = 0;
    optionsApply("{\"matter\":false}");
    uiToast("Matter uitgezet: fout");
    Serial.println("Matter liep twee keer vast en staat nu uit");
    return;
  }
  crashes++;
  started = true;
  WiFi.enableIPv6();
  Matter.setBLECommissioningEnabled(false);      // koppelen gaat via je thuiswifi
  Matter.setProductName("Wifi-afstandsbediening");
  Matter.setVendorName("DIY");
  uint32_t code = passcode();
  Matter.setSetupPasscode(code);
  Matter.setSetupDiscriminator(code % 4096);
  for (auto &b : buttons) b.begin();
  Matter.begin();
  startedAt = max<uint32_t>(1, millis());
  Serial.printf("Matter gestart, gekoppeld: %d\n", Matter.isDeviceCommissioned());
}

bool matterLinked() {
  if (!started || !Matter.isDeviceCommissioned()) return false;
  // Na het wakker worden moet de hub zich eerst weer abonneren, anders gaat een druk verloren.
  chip::DeviceLayer::PlatformMgr().LockChipStack();
  bool any = chip::app::InteractionModelEngine::GetInstance()->GetNumActiveReadHandlers(chip::app::ReadHandler::InteractionType::Subscribe) > 0;
  chip::DeviceLayer::PlatformMgr().UnlockChipStack();
  return any;
}

bool matterPress(uint8_t button) {
  if (button < 1 || button > BUTTONS || !matterLinked()) return false;
  buttons[button - 1].click();
  return true;
}

String matterJson() {
  JsonDocument doc;
  doc["started"] = started;
  bool paired = started && Matter.isDeviceCommissioned();
  doc["paired"] = paired;
  doc["linked"] = matterLinked();
  if (started && !paired) {
    doc["code"] = Matter.getManualPairingCode();
    // De link eindigt op de inhoud van de QR-code ("MT:...").
    String url = Matter.getOnboardingQRCodeUrl(), text = url.substring(url.indexOf("MT"));
    text.replace("%3A", ":");
    static uint8_t qr[qrcodegen_BUFFER_LEN_FOR_VERSION(4)], tmp[qrcodegen_BUFFER_LEN_FOR_VERSION(4)];
    if (text.startsWith("MT:") && qrcodegen_encodeText(text.c_str(), tmp, qr, qrcodegen_Ecc_LOW, 1, 4, qrcodegen_Mask_AUTO, true)) {
      JsonArray rows = doc["qr"].to<JsonArray>();
      for (int y = 0; y < qrcodegen_getSize(qr); y++) {
        String row;
        for (int x = 0; x < qrcodegen_getSize(qr); x++) row += qrcodegen_getModule(qr, x, y) ? '1' : '0';
        rows.add(row);
      }
    }
  }
  String out;
  serializeJson(doc, out);
  return out;
}

void matterForget() {
  if (started) Matter.decommission();
}
