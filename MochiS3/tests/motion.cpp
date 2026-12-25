// Host test: c++ -std=c++11 tests/motion.cpp -o /tmp/mochi-test && /tmp/mochi-test
#include "../src/motion.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>

int main() {
  Gesture g;
  // Every gesture name round-trips.
  for (int i = 0; i < G_COUNT; i++) {
    assert(gestureFromName(GESTURE_NAMES[i], g) && g == i);
  }
  // Official XiaoZhi emotions map to sensible gestures.
  assert(gestureFromName("laughing", g) && g == G_LAUGHING);
  assert(gestureFromName("crying", g) && g == G_CRYING);
  assert(gestureFromName("loving", g) && g == G_LOVE);
  assert(gestureFromName("shocked", g) && g == G_SURPRISED);
  assert(!gestureFromName("garbage", g) && g == G_NEUTRAL);
  assert(!gestureFromName(nullptr, g));

  // Nod moves tilt only, shake moves pan only, both return to center.
  assert(gesturePose(G_NOD, 220).tilt < 0 && gesturePose(G_NOD, 220).pan == 0);
  assert(gesturePose(G_SHAKE, 220).pan > 0 && gesturePose(G_SHAKE, 470).pan < 0);
  assert(gesturePose(G_SHAKE, 470).tilt == 0);
  assert(gesturePose(G_NOD, 5000).tilt == 0 && gesturePose(G_SHAKE, 5000).pan == 0);
  // Sad lowers the head and holds it.
  assert(gesturePose(G_SAD, 10000).tilt < -15);
  // Looping gestures repeat.
  assert(gesturePose(G_LISTENING, 100).tilt == gesturePose(G_LISTENING, 4900).tilt);

  // Every pose stays inside the conservative limits and moves smoothly
  // (no jump bigger than 9 ticks between 20 ms frames).
  for (int i = 0; i < G_COUNT; i++) {
    Pose prev = gesturePose(Gesture(i), 0);
    for (uint32_t t = 0; t < 12000; t += 20) {
      Pose p = gesturePose(Gesture(i), t);
      assert(p.pan >= -PAN_LIMIT && p.pan <= PAN_LIMIT);
      assert(p.tilt >= -TILT_LIMIT && p.tilt <= TILT_LIMIT);
      if (t) {
        if (abs(p.pan - prev.pan) > 9 || abs(p.tilt - prev.tilt) > 9) {
          printf("%s jumps at %u ms\n", GESTURE_NAMES[i], t);
          return 1;
        }
      }
      prev = p;
    }
  }
  // Look directions are bounded and distinct.
  assert(lookPose(LOOK_LEFT).pan == LOOK_PAN && lookPose(LOOK_RIGHT).pan == -LOOK_PAN);
  assert(LOOK_PAN <= PAN_LIMIT && LOOK_TILT <= TILT_LIMIT);
  assert(lookFromName("left") == LOOK_LEFT && lookFromName("sideways") == LOOK_BAD);
  assert(lookFromName("up left") == LOOK_UP_LEFT && lookFromName("down-right") == LOOK_DOWN_RIGHT);
  assert(lookPose(LOOK_UP_LEFT).pan > 0 && lookPose(LOOK_UP_LEFT).tilt > 0);
  // Dancing stays in small limits, and slow enough for the servos even at 180 beats a minute.
  for (int i = 1; i < 20000; i++) {
    Pose a = dancePose((i - 1) * 0.02f * 3), b = dancePose(i * 0.02f * 3); // 3 beats a second, every 20 ms
    assert(abs(b.pan) <= 36 && abs(b.tilt) <= 18);
    if (int((i - 1) * 0.06f / 8) == int(i * 0.06f / 8))
      assert(abs(b.pan - a.pan) <= 7 && abs(b.tilt - a.tilt) <= 7);
  }
  // Rate limiter.
  assert(approach(0, 10, 3) == 3 && approach(0, -10, 3) == -3 && approach(5, 6, 3) == 6);
  puts("motion tests passed");
  return 0;
}
