#pragma once
// Vier Matter-knoppen voor Apple Home, Google Home en andere Matter-hubs.
// De hub bepaalt wat een knop doet. Werkt alleen via je thuiswifi.
#include <Arduino.h>

void   matterLoop();                 // start vanzelf zodra er wifi is
bool   matterPress(uint8_t button);  // 1-4; false = nog niet klaar om te versturen
bool   matterLinked();               // een hub luistert
String matterJson();                 // koppelcode en stand
void   matterForget();               // alle koppelingen wissen (herstart nodig)
