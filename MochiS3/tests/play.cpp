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
  { // a whole game: 5 rounds, new picture every round, right score
    Guess g;
    uint32_t now = 0, rnd = 12345;
    g.start(rnd, 8, now);
    int wins = 0, last = -1;
    for (int r = 1; r <= GUESS_ROUNDS; r++) {
      assert(g.phase == GP_SHOW && g.round == r && g.picture != last && g.picture >= 0 && g.picture < 8);
      last = g.picture;
      while (g.phase != GP_WAIT)
        g.tick(rnd = rnd * 1664525u + 1013904223u, 8, now += 20);
      int pick = r % 2;
      wins += pick == g.side;
      assert(g.answer(pick, now) && g.phase == GP_REVEAL);
      assert(!g.answer(pick, now)); // a repeated answer changes nothing
      while (g.phase == GP_REVEAL || g.phase == GP_REACT)
        g.tick(rnd = rnd * 1664525u + 1013904223u, 8, now += 20);
    }
    assert(g.phase == GP_OVER && !g.running() && g.score == wins);
    g.tick(0, 8, now + 5000);
    assert(g.phase == GP_OFF);
    g.start(1, 8, 0); // nobody answers
    for (now = 0; g.phase != GP_OFF; now += 20)
      g.tick(1, 8, now);
    assert(now > GUESS_WAIT_MS && now < GUESS_WAIT_MS + 5000);
  }
  { // both sides come up about equally often
    int right = 0;
    Guess g;
    uint32_t r = 7;
    for (int i = 0; i < 4000; i++) {
      r ^= r << 13, r ^= r >> 17, r ^= r << 5;
      g.start(r, 8, 0);
      right += g.side;
    }
    assert(right > 1800 && right < 2200);
  }
  { // taps
    Taps t;
    assert(t.update(true, false, 0) == TAP_NONE && t.update(false, true, 100) == TAP_NONE);
    assert(t.update(false, false, 300) == TAP_NONE && t.update(false, false, 560) == TAP_LEFT);
    assert(t.update(false, false, 2000) == TAP_NONE);
    t.update(true, false, 3000), t.update(false, true, 3100);
    assert(t.update(true, false, 3300) == TAP_RIGHT);
    assert(t.update(false, true, 3400) == TAP_NONE && t.update(false, false, 9000) == TAP_NONE);
    t.update(true, false, 10000);
    assert(t.update(false, false, 10500) == TAP_HOLD && t.update(false, true, 11000) == TAP_NONE);
    assert(t.update(false, false, 12000) == TAP_NONE);
  }
  puts("play tests passed");
}
