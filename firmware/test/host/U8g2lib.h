#pragma once
#include "u8g2.h"
class U8G2 {
public:
  u8g2_t u;
  u8g2_t *getU8g2() { return &u; }
};
