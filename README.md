# Wifi Remote voor Home Assistant

Zelfgebouwde wifi-afstandsbediening (XIAO ESP32-S3) met schermpje. Firmware 0.5.0 en Home Assistant-integratie 0.2.0 horen bij elkaar: werk ze allebei bij.

## Bediening

| Knop | Wat het doet |
|---|---|
| Omhoog / omlaag | Lamp kiezen (bij muziek: volume) |
| OK | Aan of uit |
| OK vasthouden | Dimmen en timers; nog een keer vasthouden is terug |
| Links / rechts | Andere pagina; in een lampmenu de waarde wijzigen |
| F1 t/m F4 | Vaste lamp, werkt ook uit de slaapstand |
| F3 + F4 | Instellingen: slaaptijd, altijd aan, grote letters, IP-adres, webcode |
| F1 + F2, 3 seconden | Wifi koppelen met een QR-code |

Deze uitleg staat ook op het scherm, onder het vraagteken. Pagina's voor muziek, huis en meldingen verschijnen alleen als daar gegevens voor zijn.

Een schakelaar die in het midden staat, wacht nog op Home Assistant. "weg" betekent dat Home Assistant de lamp niet kan bereiken.

## Bijwerken vanaf 0.4.x

1. **Eerst Home Assistant.** Werk de integratie bij via HACS, of vervang de map `custom_components/wifi_remote`. Herstart Home Assistant.
2. **Dan de afstandsbediening.** Zet hem op "Altijd aan", open zijn webpagina en upload `firmware/firmware-v0.5.0.bin`.
3. Je wifi, MQTT-gegevens en lampen blijven bewaard. Zet "Altijd aan" daarna weer uit.

Zonder integratie 0.2.0 meldt het scherm "Geen antwoord", omdat de bevestiging dan ontbreekt.

De webpagina vraagt voortaan om inloggen: gebruiker `admin`, wachtwoord is de webcode op het scherm (F3 + F4).

## Nieuw installeren

1. Voeg `https://github.com/Mees1234-g/wifi-remote` toe in HACS als aangepast repository (categorie Integration), installeer en herstart.
2. Zet de firmware op de afstandsbediening. Hij toont dan een QR-code: scan die, kies je wifi en vul de MQTT-broker in.
3. Voeg in Home Assistant de integratie **Wifi Remote** toe en kies bij de opties je lampen, F1 t/m F4, sensoren en mediaspeler. Houd de afstandsbediening wakker tijdens het opslaan.

Een oud pakket `/config/packages/wifi_remote.yaml` moet weg: het mag niet tegelijk met de integratie werken.

## Melding op het scherm

Publiceer (retained, dan komt hij ook aan als de afstandsbediening slaapt) op `wifiremote/<id>/notify`:

```yaml
action: mqtt.publish
data:
  topic: wifiremote/wifiremote_a1b2c3/notify
  retain: true
  payload: '{"title": "Wasmachine klaar", "message": "Haal hem leeg"}'
```

## Beveiliging

- Het instelnetwerk heeft een eigen wachtwoord per apparaat, en de webpagina vraagt om dezelfde code.
- Vul je een ander brokeradres in, dan moet het MQTT-wachtwoord opnieuw. Zo kan het niet naar een vreemde server gaan.
- De integratie schakelt alleen lampen en schakelaars, nooit sloten of automatiseringen.
- MQTT zelf gaat onversleuteld over je eigen netwerk. Geef de afstandsbediening een eigen MQTT-gebruiker.

## Zelf bouwen en testen

- Firmware: open de map `firmware` in VS Code met PlatformIO en kies Build.
- Integratie: `pip install pytest-homeassistant-custom-component` en daarna `pytest`.
- Scherm op een pc: `sh firmware/test/host/run.sh <U8g2/src/clib> <ArduinoJson/src> <map voor plaatjes>`.

QR-code: [QR Code generator](https://www.nayuki.io/page/qr-code-generator-library) van Project Nayuki (MIT-licentie, zie `firmware/src/qrcodegen.c`).
