#pragma once
#include <Arduino.h>
struct Preferences {
  bool begin(const char *, bool) { return true; }
  void end() {}
  void clear() {}
  void remove(const char *) {}
  uint8_t getUChar(const char *, uint8_t d) { return d; }
  int8_t getChar(const char *, int8_t d) { return d; }
  uint16_t getUShort(const char *, uint16_t d) { return d; }
  bool getBool(const char *, bool d) { return d; }
  String getString(const char *, const char *d) { return d; }
  void putUChar(const char *, uint8_t) {}
  void putChar(const char *, int8_t) {}
  void putUShort(const char *, uint16_t) {}
  void putBool(const char *, bool) {}
  void putString(const char *, const char *) {}
  void putString(const char *, const String &) {}
};
