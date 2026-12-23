#pragma once
// Pure logic for MOCHI's temper and the "left or right?" game, without Arduino
// dependencies: tests/play.cpp runs it on the host. Times are millis() values.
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

// ---------------------------------------------------------------- left or right?
// MOCHI shows a picture, hides it behind one eye, and the person guesses which.
// "Left" is the person's left when facing MOCHI.
#define GUESS_ROUNDS 5
#define GUESS_WAIT_MS 45000 // no answer for this long ends the game
#define TAP_GAP_MS 450      // a second tap within this time means "right"
#define TAP_HOLD_MS 500     // holding longer means the person wants to talk

enum GuessPhase { GP_OFF, GP_SHOW, GP_SHUFFLE, GP_WAIT, GP_REVEAL, GP_REACT, GP_OVER };
static const uint16_t GUESS_MS[] = {0, 1800, 1500, 0, 2000, 1700, 4500};

struct Guess {
  GuessPhase phase = GP_OFF;
  uint32_t at = 0;
  int round = 0, score = 0, picture = 0;
  int side = 0;   // where the picture hides: 0 left, 1 right
  int picked = 0; // the person's answer

  void go(GuessPhase p, uint32_t now) {
    phase = p;
    at = now;
  }
  bool running() const { return phase != GP_OFF && phase != GP_OVER; }
  void deal(uint32_t rnd, int pictures, uint32_t now) {
    side = rnd & 1;
    // Always a different picture from the last round.
    picture = (picture + 1 + (rnd >> 8) % (pictures - 1)) % pictures;
    round++;
    go(GP_SHOW, now);
  }
  void start(uint32_t rnd, int pictures, uint32_t now) {
    round = score = 0;
    deal(rnd, pictures, now);
  }
  // Voice answers may come while the pictures are still moving; that is fine.
  bool answer(int s, uint32_t now) {
    if (phase != GP_WAIT && phase != GP_SHUFFLE && phase != GP_SHOW)
      return false;
    picked = s;
    score += won();
    go(GP_REVEAL, now);
    return true;
  }
  bool won() const { return picked == side; }
  // Moves to the next phase when its time is up; true when the phase changed.
  bool tick(uint32_t rnd, int pictures, uint32_t now) {
    if (phase == GP_OFF)
      return false;
    if (now - at < (phase == GP_WAIT ? GUESS_WAIT_MS : GUESS_MS[phase]))
      return false;
    switch (phase) {
    case GP_SHOW: go(GP_SHUFFLE, now); break;
    case GP_SHUFFLE: go(GP_WAIT, now); break;
    case GP_REVEAL: go(GP_REACT, now); break;
    case GP_REACT:
      if (round < GUESS_ROUNDS)
        deal(rnd, pictures, now);
      else
        go(GP_OVER, now);
      break;
    default: go(GP_OFF, now); break; // waited too long, or the score was shown
    }
    return true;
  }
};

// Button answers: one tap = left, two taps = right, hold = talk to MOCHI.
enum TapResult { TAP_NONE, TAP_LEFT, TAP_RIGHT, TAP_HOLD };
struct Taps {
  bool down = false, waiting = false, dead = false;
  uint32_t at = 0;
  void reset() { down = waiting = false; dead = true; } // ignore a press in progress
  TapResult update(bool pressed, bool released, uint32_t now) {
    if (pressed) {
      dead = false;
      if (waiting) {
        reset();
        return TAP_RIGHT;
      }
      down = true;
      at = now;
    } else if (released && down && !dead) {
      down = false;
      waiting = true;
      at = now;
    } else if (down && now - at >= TAP_HOLD_MS) {
      reset();
      return TAP_HOLD;
    } else if (waiting && now - at >= TAP_GAP_MS) {
      waiting = false;
      return TAP_LEFT;
    }
    return TAP_NONE;
  }
};
