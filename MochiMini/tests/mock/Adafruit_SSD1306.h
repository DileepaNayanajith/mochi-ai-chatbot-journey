#pragma once
#include "Wire.h"
enum { SSD1306_BLACK, SSD1306_WHITE, SSD1306_SWITCHCAPVCC, SSD1306_DISPLAYOFF, SSD1306_DISPLAYON };
struct Adafruit_SSD1306 {
  std::string text;
  Adafruit_SSD1306(int, int, TwoWire*, int) {}
  bool begin(int, int, bool, bool) { return true; }
  void clearDisplay() { text.clear(); }
  void print(const String& s) { text += s + "\n"; }
  void display() {}
  void setTextWrap(bool) {} void setTextColor(int) {} void setTextSize(int) {} void setCursor(int, int) {}
  void ssd1306_command(int) {}
  void drawBitmap(int, int, const uint8_t*, int, int, int) {} void drawPixel(int, int, int) {}
  void fillRect(int, int, int, int, int) {} void fillRoundRect(int, int, int, int, int, int) {}
  void fillCircle(int, int, int, int) {} void fillTriangle(int, int, int, int, int, int, int) {}
};
