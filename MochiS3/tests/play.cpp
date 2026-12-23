// Host test: c++ -std=c++11 tests/play.cpp -o /tmp/play-test && /tmp/play-test
#include "../src/play.h"
#include <cassert>
#include <cstdio>

int main() {
  { // annoyed twice: sulks; one kind act cheers it up
    Temper t;
    assert(t.kind(0) == MOOD_SAME);
    assert(t.annoy(1000) == MOOD_ANGRY && !t.sulking);
    assert(t.annoy(5000) == MOOD_SULK && t.sulking);
    assert(t.kind(9000) == MOOD_CHEER && !t.sulking);
    assert(t.annoy(10000) == MOOD_ANGRY); // starts from the beginning again
  }
  { // annoyed again while sulking: needs one more kind act, never more than 3
    Temper t;
    t.annoy(0), t.annoy(0);
    assert(t.annoy(0) == MOOD_ANGRY);
    assert(t.kind(0) == MOOD_SOFTER && t.sulking && t.kind(0) == MOOD_CHEER);
    t.annoy(0), t.annoy(0);
    for (int i = 0; i < 9; i++)
      t.annoy(0);
    assert(t.level == 3);
  }
  { // forgets one annoyance; calms down by itself; survives millis() wrapping
    Temper t;
    t.annoy(0);
    assert(t.tick(MOOD_FORGET_MS) == MOOD_SAME && t.level == 0);
    uint32_t w = 0xFFFFF000u;
    t.annoy(w), t.annoy(w);
    assert(t.tick(w + MOOD_CALM_MS - 1) == MOOD_SAME && t.sulking);
    assert(t.tick(w + MOOD_CALM_MS) == MOOD_CALM && !t.sulking);
  }
  { // five quick pokes annoy, slow presses do not
    Temper t;
    for (int i = 0; i < 4; i++)
      assert(!t.poke(i * 1000));
    assert(t.poke(4000) && !t.poke(4500));
    Temper s;
    for (int i = 0; i < 50; i++)
      assert(!s.poke(i * 3000));
  }
  puts("play tests passed");
}
