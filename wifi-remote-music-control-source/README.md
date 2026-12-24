# Wifi Remote voor Home Assistant

Bedien de XIAO ESP32-S3-afstandsbediening vanuit Home Assistant. Kies lampen en schakelaars, koppel F1–F4 en stel optionele energie-, klimaat- en mediagegevens in. De webpagina van de afstandsbediening blijft beschikbaar.

## Benodigdheden

- Home Assistant met een werkende MQTT-integratie.
- De afstandsbediening met firmware 0.4.6 of nieuwer, verbonden met dezelfde MQTT-broker.
- HACS voor installatie via een aangepast repository.

HACS installeert de Home Assistant-integratie. De firmware op de afstandsbediening wordt afzonderlijk bijgewerkt. Druk op **OK** op de muziekpagina om naar de bedieningspagina te gaan. Daar regelt omhoog/omlaag het volume, links/rechts kiest het vorige/volgende nummer, kort OK speelt af of pauzeert en lang OK stopt. Lang links brengt je terug. Hiervoor is firmware 0.4.6 of nieuwer nodig. De firmwarebron staat in `firmware/src`. Het gebouwde bestand `firmware/firmware-v0.4.6.bin` kun je via de webpagina van de afstandsbediening uploaden.

## Installeren via HACS

1. Voeg dit openbare GitHub-repository toe in HACS via het menu **Aangepaste repositories**. Kies **Integration** als categorie.
2. Zoek **Wifi Remote** in HACS en download de integratie.
3. Herstart Home Assistant.
4. Ga naar **Instellingen → Apparaten en diensten → Integratie toevoegen** en kies **Wifi Remote**.
5. Kies de apparaat-ID. Als er geen apparaat wordt gevonden, kun je de ID van de webpagina invullen.
6. Open de opties van Wifi Remote. Kies de apparaten, F1–F4 en de mediaplayer. Zet de afstandsbediening tijdens het opslaan op **Aanblijven**.

Verplaats een eerder geïnstalleerd `wifi_remote.yaml`-pakket uit `/config/packages` voordat je Home Assistant herstart. Het oude pakket en de integratie mogen dezelfde opdrachten niet allebei uitvoeren. Laat de bestaande MQTT-integratie staan.

## Gebruik

De integratie bewaart de apparaatkeuzes op de afstandsbediening. Wijzigingen via de webpagina worden ook teruggelezen. Er zijn een accusensor en knopgebeurtenissen voor automatiseringen beschikbaar. Eén uitschakeltimer per afstandsbediening wordt door Home Assistant uitgevoerd. Optionele sensoren leveren gegevens voor de schermen.

Houd de afstandsbediening wakker bij het opslaan. Als er geen bevestiging komt, controleer dan de firmwareversie en MQTT-verbinding. Zet Aanblijven na het instellen weer uit.

## HACS toevoegen

Gebruik als aangepast repository deze URL

https://github.com/Mees1234-g/wifi-remote

Kies de categorie Integration. De GitHub Action in dit project voert na upload een HACS-validatie uit.

## Controle

De firmware is voor de XIAO ESP32-S3 gecompileerd. Python en JSON zijn lokaal op syntaxis gecontroleerd. De integratie is nog niet op een draaiende Home Assistant-installatie of via HACS getest. 

## Broncode firmware

De map `firmware` bevat het PlatformIO-project voor de XIAO ESP32-S3.
