#pragma once
// Het scherm: tekenen en bedienen.
//  Pijl omhoog/omlaag = kiezen, links/rechts = andere pagina (of waarde wijzigen in een lampmenu),
//  OK = doen, OK vasthouden = meer / terug, F1-F4 = vaste lamp.
#include <Arduino.h>
#include "remote_keylogic.h"

void uiBegin();
void uiHandleKey(uint8_t key, Press type);
void uiToggleSettings();             // F3+F4
void uiToast(const char *text);      // korte melding onderin, op elke pagina
void uiHintMore();                   // de eerste keren: "Houd OK vast voor meer"
void uiDevicesChanged();
void uiDraw();
void uiMessage(const char *l1, const char *l2);   // twee regels schermvullend (bv. accu leeg)
void uiShowCharging();               // paar seconden groot in beeld: aan het opladen
bool uiAnimating();                  // lopende tekst of beweging: vaker tekenen
