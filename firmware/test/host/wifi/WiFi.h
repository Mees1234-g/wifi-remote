#pragma once
// Nagebootste wifi-radio voor test_wlan.cpp: netwerken die er zijn, verbinden kost 1,2 s.
#include <Arduino.h>
#include <set>
enum { WL_CONNECTED = 3, WIFI_AP_STA, WIFI_STA, WIFI_ALL_CHANNEL_SCAN, WIFI_CONNECT_AP_BY_SIGNAL };
struct FakeIp { std::string toString() { return "10.0.0.2"; } };
struct FakeWifi {
  std::set<std::string> there;
  std::string ssid;
  uint32_t since = 0;
  int begins = 0;
  int status() { return !ssid.empty() && there.count(ssid) && millis() - since > 1200 ? WL_CONNECTED : 0; }
  void begin(const char *s, const char *, int = 0, const uint8_t * = nullptr, bool = false) { ssid = s; since = millis(); begins++; }
  void disconnect(bool = false) { ssid = ""; }
  void mode(int) {} void setScanMethod(int) {} void setSortMethod(int) {} void persistent(bool) {}
  void setHostname(const char *) {} void setAutoReconnect(bool) {}
  void softAP(const char *, const char *) {} void softAPdisconnect(bool) {} int softAPgetStationNum() { return 0; }
  FakeIp softAPIP() { return {}; } FakeIp localIP() { return {}; } int RSSI() { return -50; }
};
extern FakeWifi WiFi;
struct FakeSerial { template <class... A> void printf(const char *, A...) {} void println(const char *) {} };
extern FakeSerial Serial;
