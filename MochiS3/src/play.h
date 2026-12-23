#pragma once
// Pure logic for MOCHI's temper, without Arduino dependencies: tests/play.cpp runs it on the host. Times are millis() values.
#include <stdint.h>
#include <string.h>

// ---------------------------------------------------------------- temper
// Twice annoyed within a few minutes: MOCHI sulks until people are kind to it
// (once per annoyance), or it calms down by itself after a while.
#define MOOD_FORGET_MS 120000 // one annoyance is forgotten after this long
#define MOOD_CALM_MS 180000   // sulking ends by itself after this long
#define POKE_COUNT 5          // this many button presses ...
#define POKE_WINDOW_MS 10000  // ... within this time annoy MOCHI

enum MoodChange { MOOD_SAME, MOOD_ANGRY, MOOD_SULK, MOOD_SOFTER, MOOD_CHEER, MOOD_CALM };

struct Temper {
  int level = 0; // annoyance; while sulking: kind acts still needed
  bool sulking = false;
  uint32_t changedAt = 0;
  uint32_t pokes[POKE_COUNT] = {};
  int pokeN = 0;

  MoodChange annoy(uint32_t now) {
    changedAt = now;
    if (sulking) {
      if (level < 3)
        level++;
      return MOOD_ANGRY;
    }
    if (++level < 2)
      return MOOD_ANGRY;
    sulking = true;
    level = 1;
    return MOOD_SULK;
  }
  MoodChange kind(uint32_t now) {
    if (!sulking) {
      level = 0;
      return MOOD_SAME;
    }
    changedAt = now;
    if (--level > 0)
      return MOOD_SOFTER;
    sulking = false;
    level = 0;
    return MOOD_CHEER;
  }
  MoodChange tick(uint32_t now) {
    if (sulking && now - changedAt >= MOOD_CALM_MS) {
      sulking = false;
      level = 0;
      return MOOD_CALM;
    }
    if (!sulking && level && now - changedAt >= MOOD_FORGET_MS)
      level = 0;
    return MOOD_SAME;
  }
  // True when this button press completes a burst of pokes.
  bool poke(uint32_t now) {
    if (pokeN && now - pokes[pokeN - 1] > POKE_WINDOW_MS)
      pokeN = 0;
    while (pokeN && now - pokes[0] > POKE_WINDOW_MS)
      memmove(pokes, pokes + 1, --pokeN * sizeof(pokes[0]));
    pokes[pokeN++] = now;
    if (pokeN < POKE_COUNT)
      return false;
    pokeN = 0;
    return true;
  }
};
