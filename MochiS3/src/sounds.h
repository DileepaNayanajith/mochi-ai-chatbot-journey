#pragma once
// MOCHI's own little noises (laugh, cry, burp, ...), synthesized from short
// segments. Pure logic, no Arduino dependencies: tests/sounds.cpp runs it on the host.
#include <math.h>
#include <stdint.h>

enum Sound {
  SND_ANGRY, SND_SAD, SND_CRYING, SND_DISGUSTED, SND_LAUGHING, SND_SULK, SND_CHEER,
  SND_BURP, SND_SNEEZE, SND_HICCUP, SND_YAWN,
  SND_SHUFFLE, SND_RIGHT_GUESS, SND_WRONG_GUESS,
  SND_COUNT, SND_NONE = SND_COUNT
};

// One glide from f0 to f1 Hz. f0 = 0 with noise = 0 is a rest.
struct Seg {
  uint16_t f0, f1, ms;
  uint8_t vibHz, vibPct; // wobble speed and depth
  uint8_t noise, buzz;   // 0-100: breath noise share, harshness of the tone
  uint8_t amp;           // 0-100
};
struct SoundDef {
  const Seg *segs;
  uint8_t count;
};

static const Seg sAngry[] = {{300, 240, 260, 28, 14, 10, 90, 85}, {0, 0, 70, 0, 0, 0, 0, 0},
                             {320, 220, 380, 28, 16, 12, 95, 95}, {520, 260, 140, 0, 0, 25, 80, 90}};
static const Seg sSad[] = {{640, 460, 480, 5, 2, 4, 10, 65}, {0, 0, 60, 0, 0, 0, 0, 0},
                           {470, 330, 620, 5, 3, 6, 10, 60}};
static const Seg sCrying[] = {{620, 900, 150, 8, 3, 5, 30, 75}, {900, 600, 380, 8, 5, 5, 30, 80},
                              {0, 0, 70, 0, 0, 0, 0, 0},
                              {600, 860, 150, 8, 3, 5, 30, 75}, {860, 540, 420, 8, 5, 5, 30, 75},
                              {0, 0, 80, 0, 0, 0, 0, 0},
                              {900, 1000, 70, 0, 0, 90, 0, 35}, {0, 0, 50, 0, 0, 0, 0, 0},
                              {900, 1000, 90, 0, 0, 90, 0, 35}};
static const Seg sDisgusted[] = {{560, 640, 130, 0, 0, 5, 50, 70}, {640, 330, 430, 6, 3, 8, 60, 80},
                                 {0, 0, 90, 0, 0, 0, 0, 0}, {330, 230, 300, 24, 18, 25, 85, 85}};
static const Seg sLaughing[] = {{880, 740, 95, 0, 0, 8, 25, 75}, {0, 0, 50, 0, 0, 0, 0, 0},
                                {1000, 820, 95, 0, 0, 8, 25, 80}, {0, 0, 50, 0, 0, 0, 0, 0},
                                {1060, 860, 95, 0, 0, 8, 25, 85}, {0, 0, 50, 0, 0, 0, 0, 0},
                                {980, 780, 95, 0, 0, 8, 25, 80}, {0, 0, 50, 0, 0, 0, 0, 0},
                                {900, 700, 95, 0, 0, 8, 25, 75}, {0, 0, 50, 0, 0, 0, 0, 0},
                                {820, 560, 190, 7, 3, 8, 25, 70}};
static const Seg sSulk[] = {{420, 520, 110, 0, 0, 30, 40, 75}, {0, 0, 60, 0, 0, 0, 0, 0},
                            {500, 280, 330, 0, 0, 20, 50, 75}};
static const Seg sCheer[] = {{620, 930, 130, 0, 0, 0, 10, 75}, {930, 1240, 130, 0, 0, 0, 10, 80},
                             {1240, 1560, 260, 9, 4, 0, 10, 80}};
static const Seg sBurp[] = {{190, 250, 130, 21, 24, 15, 95, 85}, {250, 210, 360, 23, 28, 18, 100, 100},
                            {210, 130, 200, 19, 30, 25, 95, 80}};
static const Seg sSneeze[] = {{420, 520, 210, 0, 0, 35, 10, 55}, {0, 0, 130, 0, 0, 0, 0, 0},
                              {520, 680, 240, 0, 0, 35, 10, 65}, {0, 0, 170, 0, 0, 0, 0, 0},
                              {1500, 900, 90, 0, 0, 95, 0, 95}, {900, 380, 260, 0, 0, 55, 40, 95}};
static const Seg sHiccup[] = {{480, 1250, 75, 0, 0, 5, 20, 85}, {0, 0, 725, 0, 0, 0, 0, 0},
                              {500, 1350, 75, 0, 0, 5, 20, 85}};
static const Seg sYawn[] = {{430, 720, 480, 0, 0, 12, 15, 60}, {720, 640, 300, 4, 2, 15, 15, 70},
                            {640, 260, 720, 4, 2, 22, 15, 60}};
static const Seg sShuffle[] = {{520, 760, 90, 0, 0, 0, 10, 50}, {0, 0, 130, 0, 0, 0, 0, 0},
                               {760, 520, 90, 0, 0, 0, 10, 50}, {0, 0, 130, 0, 0, 0, 0, 0},
                               {520, 760, 90, 0, 0, 0, 10, 50}, {0, 0, 130, 0, 0, 0, 0, 0},
                               {760, 1040, 120, 0, 0, 0, 10, 55}};
static const Seg sRight[] = {{784, 784, 90, 0, 0, 0, 10, 75}, {988, 988, 90, 0, 0, 0, 10, 75},
                             {1175, 1175, 90, 0, 0, 0, 10, 75}, {1568, 1568, 240, 7, 2, 0, 10, 80}};
static const Seg sWrong[] = {{440, 415, 200, 0, 0, 0, 40, 70}, {0, 0, 40, 0, 0, 0, 0, 0},
                             {392, 250, 480, 6, 4, 0, 40, 70}};

#define SND(a) {a, uint8_t(sizeof(a) / sizeof(Seg))}
static const SoundDef SOUNDS[SND_COUNT] = {
    SND(sAngry), SND(sSad),    SND(sCrying), SND(sDisgusted), SND(sLaughing), SND(sSulk),  SND(sCheer),
    SND(sBurp),  SND(sSneeze), SND(sHiccup), SND(sYawn),      SND(sShuffle),  SND(sRight), SND(sWrong)};
#undef SND

inline uint32_t soundLength(Sound s) {
  uint32_t ms = 0;
  if (s < SND_COUNT)
    for (int i = 0; i < SOUNDS[s].count; i++)
      ms += SOUNDS[s].segs[i].ms;
  return ms;
}

// Produces one sound sample by sample (about +/-9000 before the volume).
class SoundGen {
  const SoundDef *d = nullptr;
  int seg = 0, n = 0, total = 0, rate = 24000;
  float phase = 0;
  uint32_t rnd = 1;

public:
  void start(Sound s, int sampleRate) {
    d = s < SND_COUNT ? &SOUNDS[s] : nullptr;
    seg = n = 0;
    phase = 0;
    rate = sampleRate;
    total = d ? rate * d->segs[0].ms / 1000 : 0;
  }
  bool done() const { return !d; }
  int16_t next() {
    if (!d)
      return 0;
    const Seg &g = d->segs[seg];
    float u = float(n) / total, t = float(n) / rate;
    float f = g.f0 + (g.f1 - float(g.f0)) * u;
    f *= 1 + g.vibPct / 100.0f * sinf(6.2831853f * g.vibHz * t);
    phase += f / rate;
    phase -= int(phase);
    float tone = sinf(6.2831853f * phase), saw = 2 * phase - 1, b = g.buzz / 100.0f;
    tone = tone * (1 - 0.6f * b) + saw * 0.6f * b;
    rnd = rnd * 1664525u + 1013904223u;
    float hiss = float(int32_t(rnd)) / 2147483648.0f, nz = g.noise / 100.0f;
    int edge = rate / 125, left = total - n; // 8 ms fades, so segments do not click
    float env = fminf(1.0f, float(n < left ? n : left) / edge);
    float v = (tone * (1 - nz) + hiss * nz) * env * g.amp * 90.0f;
    if (++n >= total) {
      n = 0;
      if (++seg >= d->count)
        d = nullptr;
      else
        total = rate * d->segs[seg].ms / 1000;
    }
    return int16_t(v);
  }
};
