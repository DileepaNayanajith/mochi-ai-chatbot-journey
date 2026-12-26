// Just enough of Arduino to run main.cpp on a computer. The test sets the simulated pins.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#define PROGMEM
enum { LOW, HIGH, INPUT, INPUT_PULLUP, INPUT_PULLDOWN };
inline unsigned long nowMs = 0;
inline int pinLevel[22];
inline int pinModeOf[22];
inline unsigned long millis() { return nowMs; }
inline unsigned long micros() { return nowMs * 1000; }
inline void delay(int ms) { nowMs += ms; }
inline void pinMode(int p, int m) { pinModeOf[p] = m; }
inline int digitalRead(int p) { return pinLevel[p]; }
inline long random(long a, long b) { return a + rand() % (b - a); }
inline void randomSeed(unsigned long) {}
struct String : std::string {
  String(const char* s = "") : std::string(s) {}
  String(int v) : std::string(std::to_string(v)) {}
};
struct FakeSerial {
  void begin(int) {}
  void println(const char*) {}
  template <class... A> void printf(const char*, A...) {}
};
inline FakeSerial Serial;
