#pragma once
// Small pictures for the "left or right?" game, about 26 px wide, centered on
// x,y. Included by face.h. fg is the picture color, the details use the other one.
#define PICTURES 8
static const char *const PICTURE_NAMES[PICTURES] = {"STAR", "HEART", "FISH", "APPLE",
                                                    "CAT",  "CAKE",  "MOON", "FLOWER"};

static void drawPicture(int p, int x, int y, int fg) {
  int bg = !fg;
  oled.setDrawColor(fg);
  switch (p) {
  case 0: // star
    oled.drawTriangle(x, y - 14, x + 9, y + 12, x, y + 5);
    oled.drawTriangle(x, y - 14, x - 9, y + 12, x, y + 5);
    oled.drawTriangle(x - 14, y - 4, x + 14, y - 4, x, y + 6);
    break;
  case 1: // heart
    oled.drawDisc(x - 6, y - 4, 6);
    oled.drawDisc(x + 6, y - 4, 6);
    oled.drawTriangle(x - 12, y - 1, x + 12, y - 1, x, y + 12);
    break;
  case 2: // fish
    oled.drawFilledEllipse(x - 3, y, 10, 7);
    oled.drawTriangle(x + 4, y, x + 14, y - 8, x + 14, y + 8);
    oled.setDrawColor(bg);
    oled.drawDisc(x - 8, y - 2, 1);
    oled.drawLine(x - 2, y - 4, x - 2, y + 4);
    break;
  case 3: // apple
    oled.drawDisc(x - 4, y + 3, 8);
    oled.drawDisc(x + 4, y + 3, 8);
    oled.drawLine(x, y - 5, x + 2, y - 12);
    oled.drawLine(x + 1, y - 5, x + 3, y - 12);
    oled.drawFilledEllipse(x + 8, y - 10, 4, 2);
    oled.setDrawColor(bg);
    oled.drawLine(x - 8, y, x - 8, y + 4);
    oled.drawLine(x - 7, y - 1, x - 7, y + 1);
    break;
  case 4: // cat
    oled.drawTriangle(x - 11, y - 13, x - 11, y, x - 1, y - 6);
    oled.drawTriangle(x + 11, y - 13, x + 11, y, x + 1, y - 6);
    oled.drawFilledEllipse(x, y + 2, 11, 9);
    oled.setDrawColor(bg);
    oled.drawDisc(x - 5, y, 1);
    oled.drawDisc(x + 5, y, 1);
    oled.drawBox(x - 1, y + 4, 3, 2);
    oled.drawLine(x - 10, y + 5, x - 5, y + 5);
    oled.drawLine(x + 5, y + 5, x + 10, y + 5);
    break;
  case 5: // cake with a candle
    oled.drawRBox(x - 12, y, 25, 13, 2);
    oled.drawBox(x - 1, y - 8, 3, 8);
    oled.drawDisc(x, y - 11, 2);
    oled.setDrawColor(bg);
    for (int i = -12; i < 12; i += 6) { // icing
      oled.drawLine(x + i, y + 4, x + i + 3, y + 7);
      oled.drawLine(x + i + 3, y + 7, x + i + 6, y + 4);
    }
    break;
  case 6: // moon
    oled.drawDisc(x, y, 12);
    oled.setDrawColor(bg);
    oled.drawDisc(x + 6, y - 3, 10);
    break;
  default: // flower
    for (int i = 0; i < 6; i++)
      oled.drawDisc(x + int(8.5f * cosf(i * 1.0472f)), y + int(8.5f * sinf(i * 1.0472f)), 4);
    oled.setDrawColor(bg);
    oled.drawDisc(x, y, 4);
    oled.setDrawColor(fg);
    oled.drawDisc(x, y, 2);
    break;
  }
  oled.setDrawColor(1);
}
