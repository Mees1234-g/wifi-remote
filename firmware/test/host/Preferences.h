#pragma once
// Bewaart in het geheugen, zodat de test ook opslaan en opnieuw laden controleert.
#include <Arduino.h>
#include <map>
#include <vector>
struct Preferences {
  using Bytes = std::vector<uint8_t>;
  static std::map<std::string, std::map<std::string, Bytes>> &all() { static std::map<std::string, std::map<std::string, Bytes>> a; return a; }
  std::string ns;
  bool begin(const char *n, bool ro) { ns = n; return !ro || all().count(n); }
  void end() {}
  void clear() { all()[ns].clear(); }
  void remove(const char *k) { all()[ns].erase(k); }
  template <class T> T get(const char *k, T d) {
    auto &m = all()[ns];
    auto i = m.find(k);
    if (i != m.end() && i->second.size() == sizeof(T)) memcpy(&d, i->second.data(), sizeof(T));
    return d;
  }
  template <class T> void put(const char *k, T v) { all()[ns][k] = Bytes((uint8_t *)&v, (uint8_t *)&v + sizeof(v)); }
  uint8_t getUChar(const char *k, uint8_t d) { return get(k, d); }
  int8_t getChar(const char *k, int8_t d) { return get(k, d); }
  uint16_t getUShort(const char *k, uint16_t d) { return get(k, d); }
  uint32_t getUInt(const char *k, uint32_t d) { return get(k, d); }
  bool getBool(const char *k, bool d) { return get(k, d); }
  float getFloat(const char *k, float d) { return get(k, d); }
  String getString(const char *k, const char *d) { auto &m = all()[ns]; auto i = m.find(k); return i == m.end() ? d : String(i->second.begin(), i->second.end()); }
  size_t getBytesLength(const char *k) { auto &m = all()[ns]; auto i = m.find(k); return i == m.end() ? 0 : i->second.size(); }
  size_t getBytes(const char *k, void *to, size_t n) { size_t l = getBytesLength(k); if (!l || l > n) return 0; memcpy(to, all()[ns][k].data(), l); return l; }
  void putFloat(const char *k, float v) { put(k, v); }
  void putUChar(const char *k, uint8_t v) { put(k, v); }
  void putChar(const char *k, int8_t v) { put(k, v); }
  void putUShort(const char *k, uint16_t v) { put(k, v); }
  void putUInt(const char *k, uint32_t v) { put(k, v); }
  void putBool(const char *k, bool v) { put(k, v); }
  void putBytes(const char *k, const void *v, size_t n) { all()[ns][k] = Bytes((const uint8_t *)v, (const uint8_t *)v + n); }
  void putString(const char *k, const String &v) { putBytes(k, v.data(), v.size()); }
};
