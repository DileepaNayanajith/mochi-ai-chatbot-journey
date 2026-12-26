// c++ -std=c++17 -Itests/mock tests/logic.cpp -o /tmp/mochi-mini-test && /tmp/mochi-mini-test
#include "../src/main.cpp"
#include <cassert>

static void run(int ms) { for (int i = 0; i < ms; i += 5) { nowMs += 5; loop(); } }
static void touch(int pin, int ms) { pinLevel[pin] = HIGH; run(ms); pinLevel[pin] = LOW; run(100); }

// Power on a robot wired in a given way. sda < 0 means no screen is connected.
static void boot(int sda, int scl) {
  sdaPin = sclPin = touchPin = -1;
  oledReady = imageMode = screenOff = touching = holdDone = standbyPending = false;
  infoUntil = tapUntil = nextOledTry = 0; tapFace = 0; mood = MOOD_NORMAL;
  memset(pinLevel, 0, sizeof(pinLevel));
  pinLevel[2] = pinLevel[8] = pinLevel[9] = HIGH;  // pull-ups on the board
  realSda = sda; realScl = scl;
  if (sda >= 0) pinLevel[sda] = pinLevel[scl] = HIGH;
  setup(); run(300);
}

int main() {
  const int wirings[][3] = {{4, 5, 3}, {8, 9, 3}, {6, 7, 10}, {7, 6, 1}, {5, 4, 0}, {21, 20, 2 + 1}};
  for (auto& w : wirings) {
    boot(w[0], w[1]);
    assert(oledReady && sdaPin == w[0] && sclPin == w[1]);
    assert(touchPin == -1);
    touch(w[2], 20);  // too short to be a finger
    assert(touchPin == -1 && !tapUntil);
    touch(w[2], 200);
    assert(touchPin == w[2] && mood == MOOD_LOVE);
    touch(w[2], 200);
    assert(mood == MOOD_FUNNY && funnyStyle == 0);
    run(4500);
    assert(!tapUntil);
    touch(w[2], 1500);  // hold: Wi-Fi details, and no tap on release
    assert(infoUntil && display.text.find("MOCHI-AB0C") != std::string::npos && display.text.find("00000042") != std::string::npos);
    touch(w[2], 200);
    assert(!infoUntil);
  }

  boot(4, 5);  // standby
  server.args["m"] = "standby"; handlePower();
  assert(server.code == 409 && !standbyPending);  // the sensor pin is not known yet
  touch(3, 200); handlePower();
  assert(server.code == 200 && wakeMask == 1u << 3);
  pinLevel[3] = HIGH; run(1500); assert(!sleeps);  // never sleeps while touched
  pinLevel[3] = LOW; run(50); assert(sleeps);
  boot(6, 7); touch(10, 200); handlePower();
  assert(server.code == 409);  // GPIO10 cannot wake the chip

  boot(4, 5); touch(3, 200);  // photo, then a tap brings the eyes back
  server.args["plain"] = std::string(2048, 'f').c_str(); handleUpload();
  assert(server.code == 200 && imageMode);
  touch(3, 200); assert(!imageMode);
  server.args["plain"] = "zz"; handleUpload(); assert(server.code == 400);
  handlePower(); server.args["m"] = "off"; handlePower(); assert(screenOff);
  touch(3, 200); assert(!screenOff);

  boot(-1, -1); assert(!oledReady);  // loose wire, fixed later
  realSda = 4; realScl = 5; pinLevel[4] = pinLevel[5] = HIGH; run(5500);
  assert(oledReady);
  puts("ok");
}
