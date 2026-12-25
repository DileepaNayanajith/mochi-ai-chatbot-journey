#pragma once
// OLED eyes and pan/tilt head, driven from one FreeRTOS task so animation
// stays smooth while the network/audio loop blocks. Other tasks only post
// requests through the small API at the bottom (faceReact, faceBase, ...).
#include "planner.h"
#include <Arduino.h>
#include <Preferences.h>
#include <qrcode.h>
#include <U8g2lib.h>
#include <Wire.h>
#include "motion.h"
#include "pins.h"

// Flip to -1 if a servo is mounted the other way round.
#ifndef PAN_SIGN
#define PAN_SIGN 1
#endif
#ifndef TILT_SIGN
#define TILT_SIGN -1 // MOCHI's tilt servo is mounted reversed
#endif
#define MAX_STEP_PER_20MS 7 // speed limit, ~150 deg/s
#define LOOK_HOLD_MS 60000 // a look stays until a new command, or 60 s
#define AFTER_SPEECH_HOLD_MS 1500 // reaction lingers this long after TTS ends
#define SLEEP_AFTER_MS 300000UL

// No pins here: Wire is already started on PIN_I2C_SDA/SCL in initFace().
U8G2_SH1106_128X64_NONAME_F_HW_I2C oled(U8G2_R0, U8X8_PIN_NONE);

enum Base { B_IDLE, B_LISTENING, B_THINKING, B_SPEAKING };
enum Source { SRC_LOCAL, SRC_EMOTION, SRC_MCP };

struct FaceState {
  Base base = B_IDLE;
  uint32_t baseStart = 0;
  Gesture gesture = G_NEUTRAL; // motion gesture
  uint32_t gestureStart = 0;
  bool gestureActive = false;
  Gesture eyes = G_NEUTRAL; // eye expression (may differ from motion)
  uint32_t eyesStart = 0;
  bool eyesActive = false;
  uint32_t lastMcp = 0;
  bool lookActive = false;
  Pose look = {0, 0};
  uint32_t lookStart = 0;
  uint32_t lastActivity = 0;
  uint32_t holdUntil = 0; // reactions stay at least until this time
  char status[24] = "BOOT";
  char code[16] = "";
};

static FaceState faceSt;
static portMUX_TYPE faceMux = portMUX_INITIALIZER_UNLOCKED;
static bool hasOled = false, hasPwm = false;
static volatile bool servoArmed = false, armChanged = false, scanRequest = false;
static int servoPos[2] = {0, 0}; // offsets from center, task-owned
// Servo bring-up test: slow pan +/-34 ticks (~30 deg total swing), then a
// small tilt +/-20 ticks, back to neutral. Each leg takes 1.2-1.5 s.
static const Key kServoTest[] = {{0, 0, 0},      {1500, 34, 0},  {2700, 34, 0},
                                 {4700, -34, 0}, {5900, -34, 0}, {7400, 0, 0},
                                 {8000, 0, 0},   {9200, 0, 20},  {10000, 0, 20},
                                 {11600, 0, -20}, {12400, 0, -20}, {13600, 0, 0}};
// Combined pan+tilt demo: smooth loop through all diagonals and back.
static const Key kLookDemo[] = {
    {0, 0, 0},
    {1500, LOOK_PAN, 0},           {2700, LOOK_PAN, LOOK_TILT},
    {5200, -LOOK_PAN, LOOK_TILT},  {7200, -LOOK_PAN, -LOOK_TILT},
    {9700, LOOK_PAN, -LOOK_TILT},  {10900, LOOK_PAN, 0},
    {12400, 0, 0}};
static const Key *testKeys = kServoTest;
static int testCount = sizeof(kServoTest) / sizeof(Key);
static volatile uint32_t servoTestStart = 0;
static volatile bool servoTestActive = false;
// Channel finder: drives PCA9685 channels 0-3 one at a time (+/-40 ticks).
static volatile uint32_t chTestStart = 0;
static volatile bool chTestActive = false;
#define CH_TEST_MS 5000

bool i2cProbe(uint8_t a) {
  Wire.beginTransmission(a);
  return Wire.endTransmission() == 0;
}

void i2cScan() {
  int found = 0;
  Serial.print("I2C scan:");
  for (uint8_t a = 0x08; a < 0x78; a++)
    if (i2cProbe(a)) {
      Serial.printf(" 0x%02X", a);
      found++;
    }
  Serial.printf(" (%d device%s)\n", found, found == 1 ? "" : "s");
  hasOled = i2cProbe(OLED_ADDR);
  hasPwm = i2cProbe(PCA9685_ADDR);
  Serial.printf("SH1106 0x3C=%s PCA9685 0x40=%s\n", hasOled ? "OK" : "MISSING",
                hasPwm ? "OK" : "MISSING");
}

static void pcaReg(uint8_t r, uint8_t v) {
  Wire.beginTransmission(PCA9685_ADDR);
  Wire.write(r);
  Wire.write(v);
  Wire.endTransmission();
}

static void pcaInit() {
  pcaReg(0x00, 0x30); // sleep + auto-increment
  pcaReg(0xFE, 121);  // prescale: 25 MHz / (4096 * 122) = 50.0 Hz
  pcaReg(0x00, 0x20);
  delay(2);
  pcaReg(0x00, 0xA0); // restart + auto-increment
  pcaReg(0x01, 0x04); // totem-pole outputs
}

// ticks < 0 turns the channel fully off (servo limp, no pulses).
static bool pcaWrite(uint8_t ch, int ticks) {
  Wire.beginTransmission(PCA9685_ADDR);
  Wire.write(0x06 + 4 * ch);
  Wire.write(0);
  Wire.write(0);
  if (ticks < 0) {
    Wire.write(0);
    Wire.write(0x10);
  } else {
    Wire.write(ticks & 0xFF);
    Wire.write(ticks >> 8);
  }
  return Wire.endTransmission() == 0;
}

static void writeServos() {
  static uint32_t errors = 0;
  bool ok = pcaWrite(SERVO_CH_PAN, SERVO_CENTER + PAN_SIGN * servoPos[0]) &&
            pcaWrite(SERVO_CH_TILT, SERVO_CENTER + TILT_SIGN * servoPos[1]);
  if (!ok && (++errors % 50) == 1)
    Serial.printf("PCA9685 write error (%u)\n", (unsigned)errors);
}

// ---------------------------------------------------------------- eyes
static void eyeBox(int x, int y, int w, int h) {
  if (h < 4) { // too thin for rounded corners
    oled.drawBox(x - w / 2, y - 1, w, 3);
    return;
  }
  oled.drawRBox(x - w / 2, y - h / 2, w, h, h > 12 ? 6 : 2);
}

static void heart(int x, int y, int r) {
  oled.drawDisc(x - r + 1, y - 2, r);
  oled.drawDisc(x + r - 1, y - 2, r);
  oled.drawTriangle(x - 2 * r, y, x + 2 * r, y, x, y + 2 * r + 2);
}

static void arcEye(int x, int y, int r) {
  for (int i = 0; i < 4; i++)
    oled.drawCircle(x, y, r - i, U8G2_DRAW_UPPER_RIGHT | U8G2_DRAW_UPPER_LEFT);
}

// Squeezed-shut eye, like > on the left and < on the right.
static void squeezeEye(int x, int y, int inner) {
  for (int i = 0; i < 4; i++) {
    oled.drawLine(x - 10 * inner, y - 9 + i, x + 9 * inner, y - 1 + i);
    oled.drawLine(x - 10 * inner, y + 7 + i, x + 9 * inner, y - 1 + i);
  }
}

static void wavyMouth(int x, int y, int half, int amp, float phase) {
  for (int i = -half; i < half; i++) {
    int h = int(amp * sinf(i * 0.6f + phase));
    oled.drawBox(x + i, y + h, 1, 2);
  }
}

static bool speakingNow = false;
static void drawEyes(Gesture e, uint32_t now, uint32_t age, int dx, int dy) {
  const int L = 38 + dx, R = 90 + dx, Y = 26 + dy;
  bool blink = (now % 4200) < 130 && e != G_SLEEPY && e != G_HAPPY && e != G_EXCITED &&
               e != G_LOVE && e != G_LAUGHING && e != G_CRYING && e < G_BURP;
  for (int side = 0; side < 2; side++) {
    int x = side ? R : L;
    int inner = side ? -1 : 1; // direction toward the nose
    if (blink) {
      eyeBox(x, Y, 26, 2);
      continue;
    }
    switch (e) {
    case G_HAPPY:
    case G_NOD:
      arcEye(x, Y + 8, 13);
      break;
    case G_EXCITED: {
      int b = (age / 150) % 2 ? -3 : 0;
      arcEye(x, Y + 8 + b, 14);
      oled.drawPixel(x + 16, Y - 10 + b);
      oled.drawLine(x + 14, Y - 10 + b, x + 18, Y - 10 + b);
      oled.drawLine(x + 16, Y - 12 + b, x + 16, Y - 8 + b);
      break;
    }
    case G_SAD:
      eyeBox(x, Y + 4, 24, 24);
      oled.setDrawColor(0); // brows droop toward the outside
      oled.drawTriangle(x - 13 * inner, Y - 9, x + 13 * inner, Y - 9, x - 13 * inner, Y + 4);
      oled.setDrawColor(1);
      break;
    case G_ANGRY:
      eyeBox(x, Y + 2, 26, 26);
      oled.setDrawColor(0); // brows slant down toward the nose
      oled.drawTriangle(x - 14 * inner, Y - 12, x + 14 * inner, Y - 12, x + 14 * inner, Y + 3);
      oled.setDrawColor(1);
      break;
    case G_SURPRISED:
      oled.drawDisc(x, Y, 15);
      oled.setDrawColor(0);
      oled.drawDisc(x, Y, 11);
      oled.setDrawColor(1);
      oled.drawDisc(x, Y, 4);
      break;
    case G_CURIOUS:
      eyeBox(x, Y, side ? 20 : 28, side ? 14 : 32);
      break;
    case G_CONFUSED:
      if (side)
        eyeBox(x, Y + 2, 22, 10);
      else
        eyeBox(x, Y, 24, 30);
      break;
    case G_THINKING:
      eyeBox(x - 6, Y - 6, 20, 20);
      break;
    case G_LISTENING:
      eyeBox(x, Y - 2, 24, 34);
      break;
    case G_SLEEPY:
      eyeBox(x, Y + 8, 26, 5);
      break;
    case G_LOVE:
      heart(x, Y - 4, 7 + ((age / 400) % 2));
      break;
    case G_LAUGHING:
      squeezeEye(x, Y + ((age / 110) % 2 ? -2 : 1), inner);
      break;
    case G_CRYING: {
      eyeBox(x, Y - 9, 24, 18);
      oled.setDrawColor(0);
      oled.drawTriangle(x - 13 * inner, Y - 19, x + 13 * inner, Y - 19, x - 13 * inner, Y - 6);
      oled.setDrawColor(1);
      for (int i = 0; i < 2; i++) { // tears run down one after another
        int fall = (age / 40 + i * 10 + side * 5) % 20;
        int ty = Y + 6 + fall;
        if (ty < 51) {
          oled.drawDisc(x - 4 * inner, ty, 2);
          oled.drawLine(x - 4 * inner, ty - 4, x - 4 * inner, ty);
        }
      }
      break;
    }
    case G_DISGUSTED: // one eye nearly shut, the other squinting
      eyeBox(x, Y + 2, 26, side ? 6 : 13);
      for (int i = 0; i < 3; i++)
        oled.drawLine(x - 13 * inner, Y - 12 + i, x + 12 * inner, Y - 7 + i);
      break;
    case G_SULKY: // flat heavy lids, looking away
      oled.drawRBox(x - 13, Y - 4, 26, 16, 5);
      oled.drawBox(x - 13, Y - 4, 26, 5);
      oled.setDrawColor(0);
      oled.drawDisc(x - 6, Y + 5, 3);
      oled.setDrawColor(1);
      break;
    case G_BURP:
      if (age < 350)
        squeezeEye(x, Y, inner);
      else if (age < 1100)
        eyeBox(x, Y - 4, 22, 26);
      else
        arcEye(x, Y + 6, 13); // very pleased
      break;
    case G_SNEEZE:
      if (age < 750)
        eyeBox(x, Y - 4, 26, 12 - int(age / 95)); // ah ... ah ...
      else if (age < 1300)
        squeezeEye(x, Y, inner);
      else
        eyeBox(x, Y, 24, side ? 16 : 24);
      break;
    case G_HICCUP: {
      bool hic = age < 260 || (age >= 800 && age < 1060);
      eyeBox(x, Y - (hic ? 2 : 0), hic ? 26 : 24, hic ? 32 : 26);
      break;
    }
    case G_YAWN:
      eyeBox(x, Y - 4, 26, age < 500 ? 18 - int(age / 40) : age < 1700 ? 3 : 10);
      break;
    case G_SHAKE:
    case G_SPEAKING:
    case G_NEUTRAL:
    default:
      eyeBox(x, Y, 24, 32);
      break;
    }
  }
  // Small accents.
  if (e == G_CONFUSED)
    oled.drawStr(118, 12, "?");
  if (e == G_THINKING) {
    int n = (now / 400) % 4;
    for (int i = 0; i < n; i++)
      oled.drawDisc(104 + i * 7, 8, 2);
  }
  if (e == G_SLEEPY)
    oled.drawStr(110 + ((now / 600) % 2) * 3, 12, "z");
  if (e == G_ANGRY) { // comic "vein" mark
    oled.drawLine(110, 3, 113, 8);
    oled.drawLine(117, 3, 114, 8);
    oled.drawLine(110, 15, 113, 10);
    oled.drawLine(117, 15, 114, 10);
  }
  if (!speakingNow) { // while speaking, the talking mouth is drawn instead
    if (e == G_LAUGHING) {
      int h = (age / 110) % 2 ? 10 : 7;
      oled.drawRBox(53 + dx, 40, 22, h, 3);
      oled.drawBox(53 + dx, 40, 22, 3);
    } else if (e == G_CRYING)
      wavyMouth(64 + dx, 47, 10, 2, now / 90.0f);
    else if (e == G_DISGUSTED) {
      wavyMouth(64 + dx, 42, 13, 2, 0);
      oled.drawRBox(66 + dx, 43, 9, 9, 3); // tongue out
      oled.setDrawColor(0);
      oled.drawLine(70 + dx, 44, 70 + dx, 48);
      oled.setDrawColor(1);
    } else if (e == G_SULKY) // pout
      for (int i = 0; i < 2; i++)
        oled.drawCircle(64 + dx, 50 + i, 8, U8G2_DRAW_UPPER_RIGHT | U8G2_DRAW_UPPER_LEFT);
    else if (e == G_BURP && age >= 350 && age < 1100) {
      oled.drawDisc(64 + dx, 43, 6 + int(age / 90) % 3);
      oled.setDrawColor(0);
      oled.drawDisc(64 + dx, 43, 4);
      oled.setDrawColor(1);
      oled.drawStr(76 + dx, 52, "BURP!");
    } else if (e == G_SNEEZE && age < 1300) {
      if (age < 750)
        oled.drawCircle(64 + dx, 44, 2 + int(age / 250));
      else {
        oled.drawDisc(64 + dx, 42, 5);
        for (int i = -3; i <= 3; i++) { // spray
          int d = 6 + int(age - 750) / 25;
          oled.drawDisc(64 + dx + i * d / 3, min(51, 44 + d / 2 - abs(i)), 1);
        }
        oled.drawStr(2, 9, "ACHOO!");
      }
    } else if (e == G_HICCUP && (age < 260 || (age >= 800 && age < 1060))) {
      oled.drawDisc(64 + dx, 46, 3);
      oled.drawStr(74 + dx, 52, "hic!");
    } else if (e == G_YAWN && age < 2100) {
      int h = age < 700 ? int(age / 50) : age < 1500 ? 14 : max(2, 14 - int(age - 1500) / 50);
      oled.drawFilledEllipse(64 + dx, 40, 7, max(1, h * 3 / 4));
    }
  }
  if (e == G_SPEAKING || speakingNow) {
    int h = 2 + ((now / 110) * 7919 % 6);
    oled.drawRBox(56, 47 - h / 2, 16, h, h > 3 ? 2 : 0);
  }
  if (e == G_LISTENING)
    for (int i = 0; i < 5; i++) {
      int h = 2 + ((now / 90 + i * 3) * 2654435761u >> 28) % 7;
      oled.drawBox(52 + i * 5, 48 - h / 2, 3, h);
    }
}

static void drawCode(const char *code) {
  oled.setFont(u8g2_font_6x10_tf);
  oled.drawStr(4, 11, "Bind at xiaozhi.me");
  oled.setFont(u8g2_font_logisoso22_tn);
  int w = oled.getStrWidth(code);
  oled.drawStr((128 - w) / 2, 42, code);
  oled.setFont(u8g2_font_5x7_tf);
}

// Clock, countdown and alert text (set by main.cpp, drawn by the face task).
static volatile uint32_t countdownEnd = 0; // UTC seconds, 0 = none
static volatile bool calm = false;    // focus timer: no glances, the time stays on the screen
static volatile bool dancing = false; // dance mode; dancePeriod is 0 until a beat is heard
static float dancePeriod = 0;         // ms between beats
static uint32_t danceNext = 0;        // time of one beat
#define DANCE_LEAD_MS 90              // the head needs this long to get there
static char alertTitle[16] = "", alertText[44] = "";

static void drawCentered(const char *s, int y) { oled.drawStr(max(0, (128 - (int)oled.getStrWidth(s)) / 2), y, s); }

static void drawAlert(const char *title, const char *text) {
  oled.drawRFrame(0, 0, 128, 53, 4);
  oled.setFont(u8g2_font_7x14B_tf);
  drawCentered(title, 20);
  oled.setFont(u8g2_font_6x10_tf);
  char line[22];
  size_t n = strlen(text), cut = n;
  if (n > 20) { // wrap at the last space that fits
    for (cut = 20; cut > 8 && text[cut] != ' ';)
      cut--;
    if (text[cut] != ' ')
      cut = 20;
  }
  strlcpy(line, text, cut + 1);
  drawCentered(line, n > cut ? 34 : 39);
  if (n > cut) {
    strlcpy(line, text + cut + (text[cut] == ' '), 21);
    drawCentered(line, 46);
  }
  oled.setFont(u8g2_font_5x7_tf);
}

// Phone game screen (set by game.h): 1 rock-paper-scissors, 2 tic-tac-toe, 3 address.
static volatile uint8_t gameMode = 0;
static volatile uint32_t gameShownAt = 0;
#define GAME_EYES_MS 2600  // the reaction first,
#define GAME_PANEL_MS 6500 // then the board or the move, then the eyes again
static char gameBoard[10] = "", gameL1[24] = "", gameL2[24] = "";

// A QR code on the left, three short lines on the right.
static uint8_t qrBits[8 * 33];
static volatile uint8_t qrSize = 0;
static char qrText[3][12];
static void drawQr() {
  int n = qrSize, x0 = 33 - n, y0 = 32 - n;
  oled.drawBox(0, 0, 66, 64); // light background with a quiet edge
  oled.setDrawColor(0);
  for (int y = 0; y < n; y++)
    for (int x = 0; x < n; x++)
      if (qrBits[y * 8 + x / 8] >> (x & 7) & 1)
        oled.drawBox(x0 + 2 * x, y0 + 2 * y, 2, 2);
  oled.setDrawColor(1);
  oled.setFont(u8g2_font_6x10_tf);
  for (int i = 0; i < 3; i++)
    oled.drawStr(69, 18 + 14 * i, qrText[i]);
  oled.setFont(u8g2_font_5x7_tf);
}

static void drawGame(uint8_t mode, const char *board, const char *l1, const char *l2) {
  if (mode == 2) { // board on the left, cells 17 px
    for (int i = 1; i < 3; i++) {
      oled.drawHLine(2, 2 + 17 * i, 51);
      oled.drawVLine(2 + 17 * i, 2, 51);
    }
    for (int c = 0; c < 9; c++) {
      int x = 2 + (c % 3) * 17 + 8, y = 2 + (c / 3) * 17 + 8;
      if (board[c] == 'X') {
        oled.drawLine(x - 5, y - 5, x + 5, y + 5);
        oled.drawLine(x - 5, y + 5, x + 5, y - 5);
        oled.drawLine(x - 4, y - 5, x + 5, y + 4);
        oled.drawLine(x - 5, y + 4, x + 4, y - 5);
      } else if (board[c] == 'O') {
        oled.drawCircle(x, y, 6);
        oled.drawCircle(x, y, 5);
      }
    }
    oled.setFont(u8g2_font_6x10_tf);
    oled.drawStr(60, 20, "TIC TAC");
    oled.drawStr(60, 31, "TOE");
    oled.setFont(u8g2_font_7x14B_tf);
    oled.drawStr(60, 48, l2);
  } else {
    oled.drawRFrame(0, 0, 128, 53, 4);
    oled.setFont(mode == 3 ? u8g2_font_6x10_tf : u8g2_font_7x14B_tf);
    drawCentered(l1, mode == 3 ? 18 : 22);
    oled.setFont(mode == 3 ? u8g2_font_7x14B_tf : u8g2_font_6x10_tf);
    drawCentered(l2, mode == 3 ? 38 : 40);
  }
  oled.setFont(u8g2_font_5x7_tf);
}

// Photo from the camera (set by cam.h): countdown digits, then the picture.
static uint8_t photoBits[1024];
static volatile uint32_t photoUntil = 0;
static volatile uint8_t photoDigit = 0;

static void formatLeft(uint32_t left, char *b, size_t n) {
  if (left >= 3600)
    snprintf(b, n, "%u:%02u:%02u", unsigned(left / 3600), unsigned(left / 60 % 60), unsigned(left % 60));
  else
    snprintf(b, n, "%02u:%02u", unsigned(left / 60), unsigned(left % 60));
}

// ---------------------------------------------------------------- task
static volatile bool sulking = false; // set by faceSulk()
static Gesture baseGesture(Base b) {
  if (sulking && (b == B_IDLE || b == B_SPEAKING))
    return G_SULKY;
  switch (b) {
  case B_LISTENING:
    return G_LISTENING;
  case B_THINKING:
    return G_THINKING;
  case B_SPEAKING:
    return G_SPEAKING;
  default:
    return G_NEUTRAL;
  }
}

static void faceTask(void *) {
  uint32_t prev = millis(), lastDraw = 0, nextGlance = millis() + 8000, glanceEnd = 0;
  Pose glance = {0, 0};
  bool wasArmed = false;
  for (;;) {
    uint32_t now = millis();
    uint32_t dt = now - prev;
    prev = now;
    if (scanRequest) {
      scanRequest = false;
      i2cScan();
    }
    FaceState s;
    portENTER_CRITICAL(&faceMux);
    // Expire finished gestures, eyes and looks. While MOCHI is speaking (and
    // briefly afterwards) the current reaction is held instead.
    bool holding = faceSt.base == B_SPEAKING || int32_t(faceSt.holdUntil - now) > 0;
    if (faceSt.gestureActive && !holding &&
        now - faceSt.gestureStart > gestureLength(faceSt.gesture) + GESTURES[faceSt.gesture].holdMs)
      faceSt.gestureActive = false;
    if (faceSt.eyesActive && !holding &&
        now - faceSt.eyesStart > gestureLength(faceSt.eyes) + GESTURES[faceSt.eyes].holdMs)
      faceSt.eyesActive = false;
    if (faceSt.lookActive && !holding && now - faceSt.lookStart > LOOK_HOLD_MS)
      faceSt.lookActive = false;
    // Idle for a long time: get sleepy (local fallback, not AI logic).
    if (faceSt.base == B_IDLE && !faceSt.gestureActive && now - faceSt.lastActivity > SLEEP_AFTER_MS) {
      faceSt.gesture = faceSt.eyes = G_SLEEPY;
      faceSt.gestureStart = faceSt.eyesStart = now;
      faceSt.gestureActive = faceSt.eyesActive = true;
      faceSt.lastActivity = now;
    }
    if (dancing || calm) // not sleepy
      faceSt.lastActivity = now;
    s = faceSt;
    float period = dancing && s.base == B_IDLE ? dancePeriod : 0;
    uint32_t beatAt = danceNext;
    portEXIT_CRITICAL(&faceMux);

    // The beat count runs by itself and is pulled gently toward the beats that are heard.
    static float beats = 0;
    if (period > 0) {
      beats += dt / period;
      float off = int32_t(now + DANCE_LEAD_MS - beatAt) / period - beats;
      beats += 0.08f * (off - floorf(off + 0.5f));
      if (beats < 0 || beats > 3200)
        beats = 0;
    } else
      beats = 0;

    // Target pose: servo test > look command > emotion gesture > base state.
    Pose target;
    static int testLeg = -1;
    if (servoTestActive) {
      uint32_t t = now - servoTestStart;
      const Key *kServoTest = testKeys;
      const int n = testCount;
      if (t >= kServoTest[n - 1].t) {
        servoTestActive = false;
        testLeg = -1;
        Serial.printf("SERVO TEST done, pos pan=%d tilt=%d\n", servoPos[0], servoPos[1]);
      }
      int i = 1;
      while (i < n - 1 && kServoTest[i].t <= t)
        i++;
      if (i != testLeg && servoTestActive) {
        testLeg = i;
        Serial.printf("SERVO TEST -> pan %+d tilt %+d ticks (pulse %d / %d us)\n",
                      kServoTest[i].pan, kServoTest[i].tilt,
                      (SERVO_CENTER + PAN_SIGN * kServoTest[i].pan) * 20000 / 4096,
                      (SERVO_CENTER + TILT_SIGN * kServoTest[i].tilt) * 20000 / 4096);
      }
      const Key &a = kServoTest[i - 1], &b = kServoTest[min(i, n - 1)];
      float u = b.t > a.t ? min(1.0f, float(t - a.t) / float(b.t - a.t)) : 1;
      u = u * u * (3 - 2 * u);
      target = {lerpRound(a.pan, b.pan, u), lerpRound(a.tilt, b.tilt, u)};
    } else if (s.lookActive)
      target = s.look;
    else if (s.gestureActive) {
      uint32_t age = now - s.gestureStart;
      target = gesturePose(s.gesture, age);
      // Held reaction while speaking: keep its pose, add a gentle talking bob.
      if (s.base == B_SPEAKING && age > gestureLength(s.gesture)) {
        Pose bob = gesturePose(G_SPEAKING, now - s.baseStart);
        target.pan += bob.pan / 2;
        target.tilt += bob.tilt / 2;
      }
    } else if (period > 0)
      target = dancePose(beats);
    else {
      target = gesturePose(baseGesture(s.base), now - s.baseStart);
      if (s.base == B_IDLE && !sulking && !calm && !dancing) {
        if (int32_t(now - nextGlance) >= 0) {
          glance = {int(esp_random() % 21) - 10, int(esp_random() % 9) - 4};
          glanceEnd = now + 1800;
          nextGlance = now + 7000 + esp_random() % 9000;
        }
        if (int32_t(glanceEnd - now) > 0)
          target = glance;
      }
    }
    target = clampPose(target);
    int step = clampi(int(dt * MAX_STEP_PER_20MS / 20), 1, 3 * MAX_STEP_PER_20MS);
    if (sulking && !servoTestActive && !s.lookActive && !s.gestureActive)
      step = min(step, 3); // turns away slowly
    int np = approach(servoPos[0], target.pan, step);
    int nt = approach(servoPos[1], target.tilt, step);
    bool armed = servoArmed && hasPwm;
    if (armed && chTestActive) {
      static int lastCh = -1;
      uint32_t t = now - chTestStart;
      int ch = t / CH_TEST_MS;
      if (ch > 3) {
        chTestActive = false;
        lastCh = -1;
        for (int c = 0; c < 4; c++)
          pcaWrite(c, SERVO_CENTER);
        Serial.println("CHANNEL TEST done (channels 0-3 at neutral)");
      } else {
        if (ch != lastCh) {
          lastCh = ch;
          for (int c = 0; c < 4; c++)
            pcaWrite(c, SERVO_CENTER);
          Serial.printf("CHANNEL TEST: moving PCA9685 channel %d now\n", ch);
        }
        uint32_t u = t % CH_TEST_MS;
        int off = u < 500 || u > 4500 ? 0 : int(40 * sinf((u - 500) * 2 * PI / 2000));
        pcaWrite(ch, SERVO_CENTER + off);
      }
      vTaskDelay(pdMS_TO_TICKS(20));
      continue;
    }
    if (armed && !wasArmed) {
      pcaInit();
      servoPos[0] = servoPos[1] = 0; // start from neutral
      writeServos();
      Serial.println("Servos ARMED at neutral");
    } else if (!armed && wasArmed && hasPwm) {
      pcaWrite(SERVO_CH_PAN, -1);
      pcaWrite(SERVO_CH_TILT, -1);
      Serial.println("Servos DISARMED (outputs off)");
    } else if (armed && (np != servoPos[0] || nt != servoPos[1])) {
      servoPos[0] = np;
      servoPos[1] = nt;
      writeServos();
    }
    if (!armed) {
      servoPos[0] = np; // keep the virtual head moving for the eyes
      servoPos[1] = nt;
    }
    wasArmed = armed;

    if (hasOled && now - lastDraw >= 80) {
      lastDraw = now;
      Gesture e = s.eyesActive ? s.eyes : baseGesture(s.base);
      uint32_t age = s.eyesActive ? now - s.eyesStart : now - s.baseStart;
      oled.clearBuffer();
      oled.setFont(u8g2_font_5x7_tf);
      speakingNow = s.base == B_SPEAKING && e != G_LOVE && e != G_SLEEPY;
      char title[sizeof(alertTitle)], text[sizeof(alertText)], corner[12] = "";
      portENTER_CRITICAL(&faceMux);
      strlcpy(title, alertTitle, sizeof(title));
      strlcpy(text, alertText, sizeof(text));
      portEXIT_CRITICAL(&faceMux);
      uint32_t utc = uint32_t(time(nullptr)), end = countdownEnd;
      uint32_t left = end > utc && utc > 1700000000 ? end - utc : 0;
      if (left)
        formatLeft(left, corner, sizeof(corner));
      else if (utc > 1700000000) {
        Local l = toLocal(utc);
        snprintf(corner, sizeof(corner), "%02d:%02d", l.hour, l.minute);
      }
      uint8_t gm = gameMode;
      char gb[10], g1[24], g2[24];
      portENTER_CRITICAL(&faceMux);
      strlcpy(gb, gameBoard, sizeof(gb));
      strlcpy(g1, gameL1, sizeof(g1));
      strlcpy(g2, gameL2, sizeof(g2));
      portEXIT_CRITICAL(&faceMux);
      bool gameEyes = gm != 3 && ((s.eyesActive && now - s.eyesStart < GAME_EYES_MS) || now - gameShownAt > GAME_PANEL_MS);
      if (s.code[0])
        drawCode(s.code);
      else if (photoDigit) {
        char dgt[2] = {char('0' + photoDigit), 0};
        oled.drawCircle(64, 28, 25);
        oled.drawCircle(64, 28, 24);
        oled.setFont(u8g2_font_logisoso32_tn);
        drawCentered(dgt, 45);
        oled.setFont(u8g2_font_5x7_tf);
      }
      else if (gm && !title[0] && !gameEyes && s.base == B_IDLE)
        drawGame(gm, gb, g1, g2);
      else if (title[0] && (now / 2000) % 2 == 0)
        drawAlert(title, text);
      else if (left && !title[0] && s.base == B_IDLE && !dancing && (left <= 10 || (calm && !s.eyesActive) || (now / 4000) % 2)) {
        oled.setFont(left >= 3600 ? u8g2_font_logisoso22_tn : u8g2_font_logisoso32_tn);
        drawCentered(corner, 46); // big digits, alternating with the eyes
        oled.setFont(u8g2_font_5x7_tf);
      } else if (dancing && s.base == B_IDLE && !s.eyesActive) {
        float hop = period > 0 ? cosf(6.2831853f * (beats - DANCE_LEAD_MS / period)) : 0; // the screen has no delay
        drawEyes(period > 0 ? (int(beats / 8) % 2 ? G_EXCITED : G_HAPPY) : G_CURIOUS, now, now - s.baseStart,
                 -servoPos[0] / 6, int(4 * hop));
        if (period > 0) { // a note on each side in turn
          int nx = int(beats) % 2 ? 120 : 5, ny = 22 - int(3 * hop);
          oled.drawDisc(nx, ny, 2);
          oled.drawVLine(nx + 2, ny - 9, 9);
          oled.drawLine(nx + 2, ny - 9, nx + 5, ny - 6);
        }
      } else
        drawEyes(e, now, age, -servoPos[0] / 6, -servoPos[1] / 5);
      if (photoUntil && !photoDigit && int32_t(photoUntil - now) > 0) { // the photo fills the screen
        oled.clearBuffer();
        oled.drawXBM(0, 0, 128, 64, photoBits);
        oled.sendBuffer();
        vTaskDelay(pdMS_TO_TICKS(20));
        continue;
      }
      if (gameMode == 4 && !s.code[0] && !photoDigit && !title[0]) { // the code needs the full height
        oled.clearBuffer();
        drawQr();
        oled.sendBuffer();
        vTaskDelay(pdMS_TO_TICKS(60));
        continue;
      }
      oled.drawStr(2, 63, s.status);
      int cw = oled.getStrWidth(corner);
      if (oled.getStrWidth(s.status) + cw < 118)
        oled.drawStr(126 - cw, 63, corner);
      oled.sendBuffer();
    }
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

// ---------------------------------------------------------------- API
void initFace() {
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, I2C_HZ);
  i2cScan();
  if (hasOled) {
    oled.setBusClock(I2C_HZ);
    oled.begin();
  }
  if (hasPwm) {
    pcaInit();
    for (int ch = 0; ch < 16; ch++) // all outputs off until armed
      pcaWrite(ch, -1);
  }
  Preferences p;
  p.begin("mochi", true);
  servoArmed = p.getBool("servo", false);
  p.end();
  Serial.printf("Servo outputs: %s (send 'arm' / 'disarm')\n",
                servoArmed ? "ARMED (saved)" : "DISARMED");
  faceSt.lastActivity = faceSt.baseStart = millis();
  xTaskCreatePinnedToCore(faceTask, "face", 6144, nullptr, 2, nullptr, 0);
}

void servoArm(bool on) {
  Preferences p;
  p.begin("mochi", false);
  p.putBool("servo", on);
  p.end();
  servoArmed = on;
  if (!on)
    servoTestActive = chTestActive = false;
  if (!hasPwm)
    Serial.println("PCA9685 not detected: nothing to arm");
}

void channelTest() {
  if (!servoArmed || !hasPwm) {
    Serial.println("CHANNEL TEST: arm the servos first (send 'arm')");
    return;
  }
  chTestStart = millis();
  chTestActive = true;
  Serial.println("CHANNEL TEST start: channels 0,1,2,3 for 5 s each");
}

void runSequence(const Key *k, int n) {
  if (!servoArmed || !hasPwm) {
    Serial.println("SERVO TEST: arm the servos first (send 'arm')");
    return;
  }
  testKeys = k;
  testCount = n;
  servoTestStart = millis();
  servoTestActive = true;
  Serial.println("SERVO TEST start (~14 s). Send 'disarm' to stop.");
}
void servoTest() { runSequence(kServoTest, sizeof(kServoTest) / sizeof(Key)); }
void lookDemo() { runSequence(kLookDemo, sizeof(kLookDemo) / sizeof(Key)); }

void faceReact(Gesture g, Source src) {
  uint32_t now = millis();
  portENTER_CRITICAL(&faceMux);
  faceSt.lastActivity = now;
  faceSt.eyes = g;
  faceSt.eyesStart = now;
  faceSt.eyesActive = g != G_NEUTRAL;
  // An llm emotion right after an MCP gesture (e.g. a nod) changes the eyes
  // only, so it does not cancel the deliberate head movement.
  // An emotion event never cancels a requested look direction either.
  bool keepMotion = src == SRC_EMOTION &&
                    (faceSt.lookActive || (faceSt.gestureActive && now - faceSt.lastMcp < 3000));
  if (!keepMotion) {
    faceSt.gesture = g;
    faceSt.gestureStart = now;
    faceSt.gestureActive = g != G_NEUTRAL;
    faceSt.lookActive = false;
  }
  if (src == SRC_MCP)
    faceSt.lastMcp = now;
  portEXIT_CRITICAL(&faceMux);
  static const char *srcName[] = {"local", "emotion", "mcp"};
  Serial.printf("REACT %s (%s)%s\n", GESTURE_NAMES[g], srcName[src],
                keepMotion ? " eyes only" : "");
}

void faceBase(Base b) {
  portENTER_CRITICAL(&faceMux);
  if (faceSt.base != b) {
    if (faceSt.base == B_SPEAKING) // let the reaction linger a moment after speech
      faceSt.holdUntil = millis() + AFTER_SPEECH_HOLD_MS;
    if (b == B_LISTENING) { // a new turn clears the previous reaction
      faceSt.gestureActive = faceSt.eyesActive = false; // keep a requested look
      faceSt.holdUntil = 0;
    }
    faceSt.base = b;
    faceSt.baseStart = millis();
  }
  faceSt.lastActivity = millis();
  if (b != B_IDLE && faceSt.gestureActive && faceSt.gesture == G_SLEEPY)
    faceSt.gestureActive = faceSt.eyesActive = false; // wake up
  portEXIT_CRITICAL(&faceMux);
}

void faceLook(LookDir d) {
  portENTER_CRITICAL(&faceMux);
  faceSt.look = lookPose(d);
  faceSt.lookStart = faceSt.lastActivity = millis();
  faceSt.lookActive = d != LOOK_CENTER;
  faceSt.lastMcp = millis();
  if (faceSt.gestureActive && faceSt.gesture == G_SLEEPY)
    faceSt.gestureActive = faceSt.eyesActive = false;
  portEXIT_CRITICAL(&faceMux);
  Serial.printf("LOOK pan=%d tilt=%d\n", lookPose(d).pan, lookPose(d).tilt);
}

void faceStatus(const char *s) {
  portENTER_CRITICAL(&faceMux);
  strlcpy(faceSt.status, s, sizeof(faceSt.status));
  portEXIT_CRITICAL(&faceMux);
}

void faceCountdown(uint32_t endUtc) { countdownEnd = endUtc; }
void faceCalm(bool on) { calm = on; }
void faceDance(float periodMs, uint32_t beatAt) {
  portENTER_CRITICAL(&faceMux);
  dancePeriod = periodMs;
  danceNext = beatAt;
  portEXIT_CRITICAL(&faceMux);
}
void faceDancing(bool on) {
  faceDance(0, 0);
  dancing = on;
}

// Shows a banner over the eyes; an empty title removes it. The screen font has
// no Sinhala letters, so such text is left out (Mochi says it instead).
void faceAlert(const char *title, const char *text) {
  bool ascii = true;
  for (const char *c = text; *c; c++)
    ascii &= uint8_t(*c) < 128;
  portENTER_CRITICAL(&faceMux);
  strlcpy(alertTitle, title, sizeof(alertTitle));
  strlcpy(alertText, ascii ? text : "", sizeof(alertText));
  portEXIT_CRITICAL(&faceMux);
}

void faceGame(uint8_t mode, const char *board, const char *l1, const char *l2);
void faceQr(const String &data, const char *l1, const char *l2, const char *l3) {
  QRCode q;
  static uint8_t work[140];
  if (qrcode_initText(&q, work, 3, ECC_LOW, data.c_str()))
    return;
  static uint8_t bits[sizeof(qrBits)];
  memset(bits, 0, sizeof(bits));
  for (int y = 0; y < q.size; y++)
    for (int x = 0; x < q.size; x++)
      if (qrcode_getModule(&q, x, y))
        bits[y * 8 + x / 8] |= 1 << (x & 7);
  portENTER_CRITICAL(&faceMux);
  memcpy(qrBits, bits, sizeof(bits));
  qrSize = q.size;
  strlcpy(qrText[0], l1, sizeof(qrText[0]));
  strlcpy(qrText[1], l2, sizeof(qrText[1]));
  strlcpy(qrText[2], l3, sizeof(qrText[2]));
  portEXIT_CRITICAL(&faceMux);
  faceGame(4, nullptr, nullptr, nullptr);
}

void faceGame(uint8_t mode, const char *board, const char *l1, const char *l2) {
  portENTER_CRITICAL(&faceMux);
  strlcpy(gameBoard, board ? board : "", sizeof(gameBoard));
  strlcpy(gameL1, l1 ? l1 : "", sizeof(gameL1));
  strlcpy(gameL2, l2 ? l2 : "", sizeof(gameL2));
  gameMode = mode;
  gameShownAt = millis();
  faceSt.lastActivity = millis();
  portEXIT_CRITICAL(&faceMux);
}

void facePhotoCount(int digit) {
  photoUntil = 0;
  photoDigit = digit;
}
void facePhoto(const uint8_t *bits, uint32_t ms) {
  photoUntil = 0;
  memcpy(photoBits, bits, sizeof(photoBits));
  photoDigit = 0;
  photoUntil = millis() + ms;
}

// Sulking: idle and speaking use the sulky eyes, with the head turned away.
void faceSulk(bool on) {
  portENTER_CRITICAL(&faceMux);
  if (sulking != on)
    faceSt.baseStart = millis();
  sulking = on;
  portEXIT_CRITICAL(&faceMux);
}

void faceCode(const char *c) {
  portENTER_CRITICAL(&faceMux);
  strlcpy(faceSt.code, c ? c : "", sizeof(faceSt.code));
  portEXIT_CRITICAL(&faceMux);
}

void faceWake() {
  portENTER_CRITICAL(&faceMux);
  faceSt.lastActivity = millis();
  if (faceSt.gestureActive && faceSt.gesture == G_SLEEPY)
    faceSt.gestureActive = faceSt.eyesActive = false;
  portEXIT_CRITICAL(&faceMux);
}
