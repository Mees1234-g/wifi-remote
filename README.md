# Wifi Remote voor Home Assistant

Zelfgebouwde wifi-afstandsbediening (XIAO ESP32-S3) met schermpje. Vanaf firmware 0.9.0 kies je op de webpagina hoe hij verbindt: Shelly via wifi, VEXON, Home Assistant, Shelly via Bluetooth, Shelly via hun eigen wifi, of Matter. Gebruik je Home Assistant, dan hoort daar integratie 0.4.0 bij.

## Bediening

| Knop | Wat het doet |
|---|---|
| Omhoog / omlaag | Lamp kiezen (bij muziek: volume) |
| OK | Aan of uit |
| OK vasthouden | Menu: aan/uit, dimmen en timers; nog een keer vasthouden is terug |
| Links / rechts | Andere pagina; in een lampmenu de waarde wijzigen |
| F1 t/m F4 | Vaste lamp of vast apparaat, kort of lang indrukken; werkt ook uit de slaapstand |
| F3 + F4 | Instellingen: slaaptijd, altijd aan, grote letters, IP-adres, accu ijken, webcode |
| F1 + F2, 3 seconden | Wifi koppelen met een QR-code |

Deze uitleg staat ook op het scherm, onder het vraagteken. Pagina's voor muziek, huis en meldingen verschijnen alleen als daar gegevens voor zijn.

Er zijn zes pagina's: Lampen, Apparaten, Muziek, Huis, Meldingen en Uitleg. Op de webpagina vink je aan welke je wilt zien. Een aangevinkte pagina staat er altijd, ook als er nog niets op te zien is. Muziek, Huis en Meldingen werken alleen met Home Assistant. Bij een nieuwe melding staat er een stipje bij de bel.

Zo lees je de schakelaar achter een naam:

- **knippert**: de opdracht is onderweg.
- **gevuld bolletje**: dit is de echte stand.
- **open bolletje**: de laatst bekende stand, nog niet bevestigd (net wakker, of via Bluetooth).
- **"weg"**: niet bereikbaar.

Staat er "... reageert niet", dan heeft Home Assistant de opdracht wel verstuurd, maar meldt de lamp geen nieuwe stand (vanaf integratie 0.3.0).

## Muziek

Kies eerst in Home Assistant je speler: Instellingen > Apparaten en diensten > Wifi Remote > Configureren > **Mediaplayer**. Houd de afstandsbediening daarbij wakker.

| Knop op de pagina Muziek | Wat hij doet |
|---|---|
| OK | Afspelen of pauze |
| Omhoog / omlaag | Volume |
| OK vasthouden | Naar vorige/volgende; nog een keer OK is terug |
| Daarna links / rechts kort | Vorig of volgend nummer |
| Daarna links / rechts vasthouden | Spoelen, tot je loslaat |

Bij radio kun je niet spoelen of naar het volgende nummer. Het scherm zegt dan "Kan niet bij deze bron".

## Namen en indeling

Op de webpagina bij **Namen en indeling op het schermpje** verander je elke naam, kies je per stuk Lamp of Apparaat en zet je ze op volgorde. Klik daarna op **Opslaan**. De namen kunnen ook in Home Assistant: bij Wifi Remote op Configureren, in de tweede stap. Hooguit 23 tekens; past een naam niet, dan loopt hij langs als je hem kiest.

## Kiezen hoe hij verbindt

Open de webpagina (IP-adres: F3 + F4) en kies bij **Hoe wil je verbinden?** wat je gebruikt. Wat uit staat, start niet en zie je ook niet op de pagina. Daaronder kies je welke pagina's op het schermpje komen, en of je timers in het menu van een lamp wilt. Klik op **Keuzes opslaan en herstarten**.

| Verbinding | Thuiswifi nodig | Zie je de echte stand? | Wat is er nodig? |
|---|---|---|---|
| Shelly via wifi | ja | ja | niets extra |
| VEXON | ja | ja | koppelcode uit VEXON Config |
| Home Assistant | ja | ja | MQTT en integratie 0.4.0 |
| Shelly via Bluetooth | nee | nee, alleen "verstuurd" | script op de Shelly (geen Gen1) |
| Shelly via hun eigen wifi | nee | ja | een hoofd-Shelly (Plus, Pro of nieuwer) |
| Matter | ja | nee, het zijn knoppen | hub van Apple of Google |

Matter en Bluetooth kunnen niet tegelijk aan.

### VEXON
1. Klik op **Zoeken** (adres `vexon.local` of het IP-adres).
2. Vergelijk de vingerafdruk met die in VEXON Config, bij Beveiliging.
3. Maak daar bij Beveiliging, Schermen een koppelcode en vul die in. Klik op **Klopt, koppelen**.
4. Kies de lampen en klik op **Opslaan**.

Voeg je dezelfde Shelly ook toe bij **Shelly toevoegen**, dan bedient hij hem rechtstreeks als VEXON weg is. Timers van VEXON-lampen werken alleen op die manier.

### Shelly via Bluetooth
Klik bij de Shelly op **Aanzetten**. Er komt een script `afstandsbediening` op de Shelly. Elk bericht heeft een handtekening en een volgnummer, dus een ander kan het niet namaken of nog eens afspelen. Schakelt hij niet, herstart de Shelly dan een keer.

### Shelly via hun eigen wifi
Kies de hoofd-Shelly en klik op **Klaarzetten**, terwijl je thuiswifi werkt. Alle bekende Shelly's krijgen dan hun eigen netwerk met een nieuw wachtwoord, en Gen1-dimmers krijgen het netwerk van de hoofd-Shelly als reservewifi. Meestal kunnen er 4 of 5 apparaten op zo'n netwerk. Test het door je router even uit te zetten. Vindt hij na 5 seconden geen thuiswifi, dan kiest hij vanzelf Bluetooth of het Shelly-netwerk. Op het scherm staat dan `BT` als hij Bluetooth gebruikt.

### Matter
Voeg op de webpagina een of meer knoppen toe en scan de QR-code in de app van Apple of Google. Daar kies je wat elke knop doet. Het apparaat is niet gecertificeerd; Apple waarschuwt daarvoor. Google Home vraagt eerst een project in de Google Home Developer Console met leverancier `FFF1` en product `8000`. Loopt Matter twee keer vast bij het starten, dan zet hij zichzelf uit.

## Shelly's rechtstreeks bedienen

1. Open de webpagina van de afstandsbediening (IP-adres: F3 + F4). Zet hem eerst op **Altijd aan**.
2. Klik bij **Shelly toevoegen** op **Shelly's zoeken** en kies er een. Vindt hij niets, vul dan het IP-adres in.
3. Heeft de Shelly een wachtwoord, vul dat in en klik op **Uitlezen**. De gebruikersnaam moet `admin` zijn.
4. Klik op **Toevoegen** bij de uitgangen die je wilt, kies F1 t/m F4 en klik op **Opslaan**.

Goed om te weten:

- Werkt met Gen1 (zoals Dimmer 2) en met Plus, Pro, Gen3 en Gen4: uitgangen die aan/uit gaan of dimmen. Rolluiken en kleurenstrips niet.
- Maximaal 24 lampen en apparaten, waarvan 16 via Home Assistant. Ze mogen door elkaar staan. Slaat Home Assistant een nieuwe lijst op, dan blijven je Shelly's staan.
- Timers lopen in de Shelly zelf, dus ook als de afstandsbediening slaapt.
- Voor elke eerste opdracht controleert hij of op dat IP-adres nog dezelfde Shelly zit. Krijgt een Shelly een ander adres, dan zoekt hij hem zelf op. Een vast IP-adres in je router is het betrouwbaarst.
- Staat bij een Shelly **Enhanced Security** (firmware 2.0 en hoger) aan, dan kan hij nog niet verbinden.
- Zet er niets op dat niet per ongeluk uit mag, zoals een boiler.

## Bijwerken vanaf 0.4.x

1. **Eerst Home Assistant.** Werk de integratie bij via HACS, of vervang de map `custom_components/wifi_remote`. Herstart Home Assistant.
2. **Dan de afstandsbediening.** Zet hem op "Altijd aan", open zijn webpagina en upload `firmware/firmware-v0.12.0.bin`.
3. Je wifi, MQTT-gegevens en lampen blijven bewaard. Zet "Altijd aan" daarna weer uit.

Zonder integratie 0.2.0 of nieuwer meldt het scherm "Geen antwoord", omdat de bevestiging dan ontbreekt.

De webpagina vraagt voortaan om inloggen: gebruiker `admin`, wachtwoord is de webcode op het scherm (F3 + F4).

## Accu ijken

Komt hij vol geladen niet op 100%? Laad hem helemaal op tot het laadlampje uit is, trek de USB-kabel los en wacht een paar minuten. Kies dan Instellingen (F3 + F4) → **Accu vol** en druk twee keer op OK.

Klopt de getoonde spanning zelf niet met je multimeter, vul de gemeten waarde dan in op de webpagina bij **Accu ijken**. Doe dat vóór het instellen van "Accu vol".

## Zien of hij aan de lader hangt

Leg je hem op de lader, dan komt "Aan het opladen" met het percentage in beeld, ook als hij sliep (binnen ongeveer een halve minuut). Daarna staat er een bliksem naast de accu.

- **Computer:** herkend aan het USB-dataverkeer.
- **Gewone lader:** herkend aan het sprongetje van de accuspanning. Dat is een schatting: bij een bijna volle accu kan hij het missen. Na een firmware-update moet de lader er één keer uit en weer in.
- **Helemaal zeker (optioneel):** 10 kΩ van de **5V**-pin van de XIAO naar **D6** op J4 en 20 kΩ van **D6** naar **GND**, met de accu en USB los. Op D6 staat dan ongeveer 3 V met de lader erin. Verbind 5V nooit rechtstreeks met D6 of 3V3.

De drempels staan in `firmware/src/remote_charge.h`. In slaap kijkt hij elke 30 seconden (`CHARGE_CHECK_S` in `remote_sleep.cpp`); vaker kijken kost meer stroom.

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
- Shelly-wachtwoorden staan alleen op de afstandsbediening en zijn niet terug te lezen op de webpagina. Gen1 stuurt het wachtwoord onversleuteld over je eigen netwerk; dat kan bij Gen1 niet anders.
- VEXON gaat via https. Alleen de miniserver met het certificaat dat je bij het koppelen hebt gecontroleerd, wordt vertrouwd. Raak je de afstandsbediening kwijt, trek hem dan in bij VEXON Config, Beveiliging.
- MQTT zelf gaat onversleuteld over je eigen netwerk. Geef de afstandsbediening een eigen MQTT-gebruiker.

## Zelf bouwen en testen

- Firmware: open de map `firmware` in VS Code met PlatformIO en kies Build.
- Integratie: `pip install pytest-homeassistant-custom-component` en daarna `pytest`.
- Verbindingen op een pc tegen nagemaakte Shelly's en VEXON, het Bluetooth-script en de wifi-keuze (Linux): `sh firmware/test/host/run_shelly.sh <U8g2/src/clib> <ArduinoJson/src>`.
- Scherm op een pc: `sh firmware/test/host/run.sh <U8g2/src/clib> <ArduinoJson/src> <map voor plaatjes>`.

QR-code: [QR Code generator](https://www.nayuki.io/page/qr-code-generator-library) van Project Nayuki (MIT-licentie, zie `firmware/src/qrcodegen.c`).
