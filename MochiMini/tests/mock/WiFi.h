#pragma once
#include "Arduino.h"
enum { WIFI_OFF, WIFI_AP, WIFI_POWER_8_5dBm };
struct FakeIp { String toString() { return "192.168.4.1"; } };
struct FakeWifi {
  void mode(int) {}
  bool softAP(String, String) { return true; }
  void softAPdisconnect(bool) {}
  void setTxPower(int) {}
  FakeIp softAPIP() { return {}; }
};
inline FakeWifi WiFi;
