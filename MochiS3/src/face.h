#pragma once
#include <Wire.h>
#include <U8g2lib.h>
#include "motion.h"
U8G2_SH1106_128X64_NONAME_F_HW_I2C oled(U8G2_R0, U8X8_PIN_NONE, 6, 5);
bool pwm, screen;
Mood feeling = Calm;
uint32_t since;
String status = "BOOT";
void reg(int r, int val) {
  Wire.beginTransmission(0x40);
  Wire.write(r);
  Wire.write(val);
  Wire.endTransmission();
}
bool probe(int a) {
  Wire.beginTransmission(a);
  return Wire.endTransmission() == 0;
}
void initFace() {
  Wire.begin(5, 6, 400000);
  screen = probe(0x3c);
  pwm = probe(0x40);
  Serial.printf("SH1106=%d PCA9685=%d\n", screen, pwm);
  if (screen) {
    oled.setBusClock(400000);
    oled.begin();
    oled.setFont(u8g2_font_6x10_tf);
  }
  if (pwm) {
    reg(0, 0x30);
    reg(254, 121);
    reg(0, 0x20);
    delay(2);
    reg(0, 0xa0);
  }
}
void react(const char *s) {
  feeling = mood(s);
  since = millis();
  Serial.printf("Reaction %d\n", int(feeling));
}
void tick() {
  static uint32_t prev, draw;
  static int pos[] = {307, 307};
  static bool initial = true;
  uint32_t now = millis(), age = now - since;
  if (now - prev < 20)
    return;
  prev = now;
  if (age > 3000)
    feeling = Calm;
  if (pwm)
    for (int i = 0; i < 2; i++) {
      int d = target(feeling, age, i) - pos[i];
      if (!initial && !d)
        continue;
      pos[i] += constrain(d, -2, 2);
      Wire.beginTransmission(0x40);
      Wire.write(6 + 4 * i);
      Wire.write(uint8_t(0));
      Wire.write(uint8_t(0));
      Wire.write(pos[i] & 255);
      Wire.write(pos[i] >> 8);
      Wire.endTransmission();
    }
  initial = false;
  if (!screen || now - draw < 125)
    return;
  draw = now;
  oled.clearBuffer();
  for (int x : {38, 90}) {
    if (now % 4000 < 150)
      oled.drawBox(x - 13, 24, 26, 3);
    else if (feeling == Joy) {
      for (int i = 0; i < 4; i++)
        oled.drawCircle(x, 31, 14 - i,
                        U8G2_DRAW_UPPER_RIGHT | U8G2_DRAW_UPPER_LEFT);
    } else if (feeling == Wow)
      oled.drawDisc(x, 24, 18);
    else if (feeling == Sad || feeling == No) {
      int a = (x == 38 ? 1 : -1) * (feeling == Sad ? 1 : -1);
      for (int i = 0; i < 8; i++)
        oled.drawLine(x - 13, 22 + i + 6 * a, x + 13, 22 + i - 6 * a);
    } else
      oled.drawRBox(x - 12, 9, 24, feeling == Curious && x == 38 ? 18 : 32, 8);
  }
  oled.drawStr(3, 61, status.c_str());
  oled.sendBuffer();
}
