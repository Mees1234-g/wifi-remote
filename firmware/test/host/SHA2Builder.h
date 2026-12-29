#pragma once
// Zelfde interface als SHA2Builder van Arduino-ESP32, met OpenSSL erachter.
#include <Arduino.h>
#include <openssl/sha.h>
struct SHA256Builder {
  std::string data, hex;
  void begin() { data.clear(); }
  void add(const uint8_t *d, size_t n) { data.append((const char *)d, n); }
  void calculate() {
    unsigned char h[32];
    SHA256((const unsigned char *)data.data(), data.size(), h);
    hex.clear();
    char b[3];
    for (unsigned char c : h) { snprintf(b, sizeof(b), "%02x", c); hex += b; }
  }
  String toString() { return hex; }
};
