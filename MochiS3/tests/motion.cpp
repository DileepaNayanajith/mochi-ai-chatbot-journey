#include "../src/motion.h"
#include <cassert>
int main() {
  assert(mood("happy") == Joy && mood("sad") == Sad && mood("shake") == No);
  assert(mood("garbage") == Calm);
  assert(target(Yes, 0, true) > 307 && target(Yes, 450, true) < 307);
  assert(target(No, 0, false) > 307 && target(No, 400, false) < 307);
  for (int i = 0; i <= 6; i++)
    for (int axis = 0; axis < 2; axis++)
      for (int t = 0; t < 4000; t++) {
        int n = target(Mood(i), t, axis);
        assert(n >= 282 && n <= 332);
        if (t >= 1450)
          assert(n == 307);
      }
}
