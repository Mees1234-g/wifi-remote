#pragma once
#include <Arduino.h>

void powerLoad();
uint16_t powerTimeoutSeconds();
void powerSetTimeoutSeconds(uint16_t seconds);
bool powerAlwaysOn();
void powerSetAlwaysOn(bool enabled);
bool powerBigText();
void powerSetBigText(bool enabled);
