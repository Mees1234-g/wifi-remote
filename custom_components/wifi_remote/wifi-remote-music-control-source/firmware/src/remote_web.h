#pragma once
// Webinterface (poort 80): status, wifi- en Home Assistant-instellingen, firmware-update.
void webBegin();
void webLoop();
bool webRestartPending();
