#pragma once
#include "Arduino.h"
inline int realSda = -1, realScl = -1;
struct TwoWire {
  int sda = -1, scl = -1, address = 0;
  bool begin(int a, int b, int) { sda = a; scl = b; return true; }
  void end() { sda = scl = -1; }
  void setTimeOut(int) {}
  void beginTransmission(int a) { address = a; }
  int endTransmission() { return address == 0x3C && sda == realSda && scl == realScl ? 0 : 2; }
};
inline TwoWire Wire;
