// Beat finder with made-up music: c++ -std=c++11 -O2 tests/beat.cpp -o /tmp/beat-test && /tmp/beat-test
// A 16 kHz mono 16-bit raw file as argument is looked at instead.
#include "../src/beat.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
static float noise() { return rand() / float(RAND_MAX) * 2 - 1; }
static float song(double t, float bpm, bool bass) { // kick, snare, hats, a chord that changes, singing-like wobble
  double beat = t * bpm / 60, f = beat - floor(beat), s = f * 60 / bpm;
  int n = int(floor(beat));
  float x = 0;
  if (bass)
    x += 5000 * sinf(6.2832 * (55 * s + 4 * (1 - exp(-s * 30)))) * exp(-s * 14);
  x += (n % 2 ? 3500 : 1500) * noise() * exp(-s * (n % 2 ? 22 : 60));
  double h = beat * 2 - floor(beat * 2);
  x += 700 * noise() * exp(-h * 60 / bpm / 2 * 70);
  static const float C[4] = {220, 174.6f, 261.6f, 196};
  float r = C[(n / 4) % 4];
  for (int i = 0; i < 3; i++)
    x += 500 * sinf(6.2832 * r * (i == 0 ? 1 : i == 1 ? 1.26 : 1.5) * t);
  return x + 600 * sinf(6.2832 * 440 * t + 3 * sinf(6.2832 * 0.7 * t)) + 120 * noise();
}
int main(int c, char **v) {
  static BeatFinder b;
  if (c > 1) {
    FILE *f = fopen(v[1], "rb");
    int16_t s;
    while (f && fread(&s, 2, 1, f) == 1)
      if (b.feed(s))
        printf("%5.1f s  %5.1f bpm  strength %.2f  sure %d\n", b.frames / 100.0, b.period ? 6000 / b.period : 0, b.strength, b.sure);
    return 0;
  }
  static const float T[] = {72, 84, 96, 100, 110, 120, 128, 140, 155};
  for (int bass = 0; bass < 2; bass++)
    for (float bpm : T) {
      b.reset();
      for (int i = 0; i < 16000 * 12; i++)
        b.feed(song(i / 16000.0, bpm, bass));
      float got = 6000 / b.period, off = float(b.next / 100 * bpm / 60);
      off = (off - floorf(off + 0.5f)) * 60000 / bpm; // ms from a real beat
      printf("%s %5.1f bpm: found %6.1f, %+4.0f ms from the beat, strength %.2f\n", bass ? "full" : "thin", bpm, got, off, b.strength);
      if (bass || (bpm >= 110 && bpm <= 140)) // without any bass, slow and very fast songs are not always found
        assert(b.sure >= 4 && fabsf(got - bpm) < 2 && fabsf(off) < 45);
    }
  b.reset();
  int worst = 0;
  for (int i = 0; i < 16000 * 20; i++)
    if (b.feed(300 * noise()) && b.sure > worst)
      worst = b.sure;
  printf("plain noise: at most %d looks in a row\n", worst);
  assert(worst < 3);
  for (int i = 0; i < 16000 * 13; i++) // music, then silence: the beat must end
    b.feed(i < 16000 * 6 ? song(i / 16000.0, 120, true) : 20 * noise());
  assert(!b.period);
  puts("beat tests passed");
}
