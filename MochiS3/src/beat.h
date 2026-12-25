#pragma once
// Finds the beat of music in microphone sound (16 kHz). Pure logic: tests/beat.cpp runs it
// on a computer. feed() takes samples; every half second it looks at the last 6 seconds.
#include <math.h>
#include <stdint.h>
#include <string.h>

#ifndef BEAT_MIN
#define BEAT_MIN 0.25f // how regular a sound must be to count as music
#endif

struct BeatFinder {
  static const int FRAME = 160, N = 600, BANDS = 6; // 10 ms frames, 6 s
  float env[N];                          // how much louder each frame got, in all bands
  uint32_t frames;
  float period;   // frames between beats, 0 = no beat
  double next;    // frame number of a coming beat
  float strength; // 0-1, how regular the sound is
  int sure;       // looks in a row that agreed, up to 6

  BeatFinder() { reset(); }
  void reset() { memset(this, 0, sizeof(*this)); }

  // true when period / next / sure were updated
  bool feed(float x) {
    // six band filters (centre 100, 250, 600, 1400, 3000, 5500 Hz), so a drum is still
    // heard when a voice or a chord is louder in another band
    static const float GAIN[6] = {0.01925f, 0.04672f, 0.10452f, 0.20714f, 0.31598f, 0.29365f},
                       BACK1[6] = {-1.95998f, -1.89738f, -1.74147f, -1.35206f, -0.52353f, 0.78485f},
                       BACK2[6] = {0.96150f, 0.90656f, 0.79095f, 0.58573f, 0.36805f, 0.41269f};
    for (int i = 0; i < BANDS; i++) {
      float y = GAIN[i] * x + z1[i];
      z1[i] = z2[i] - BACK1[i] * y;
      z2[i] = -GAIN[i] * x - BACK2[i] * y;
      sum[i] += y * y;
    }
    if (++fill < FRAME)
      return false;
    static const float WEIGHT[6] = {1, 1, 1, 1, 0.7f, 0.5f}; // servo noise is high: it counts less
    float up = 0;
    for (int i = 0; i < BANDS; i++) {
      float v = logf(1 + sum[i] / FRAME / (40 * 40));
      if (v > last[i])
        up += WEIGHT[i] * (v - last[i]);
      last[i] = v;
      sum[i] = 0;
    }
    fill = 0;
    env[frames % N] = frames ? up : 0;
    frames++;
    if (frames < 300 || frames % 50)
      return false;
    look();
    return true;
  }

private:
  float z1[BANDS], z2[BANDS], sum[BANDS], last[BANDS];
  int fill;
  float a[N];
  int m;

  float corr(int lag) const {
    float s = 0;
    for (int i = lag; i < m; i++)
      s += a[i] * a[i - lag];
    return s / (m - lag);
  }
  void look() {
    m = frames < uint32_t(N) ? int(frames) : N;
    float mean = 0;
    for (int i = 0; i < m; i++)
      mean += a[i] = env[(frames - m + i) % N];
    mean /= m;
    float peak = 0, late = 0; // has the music stopped?
    for (int i = 0; i < m; i++) {
      a[i] -= mean;
      if (a[i] > peak)
        peak = a[i];
      if (i >= m - 170 && a[i] > late)
        late = a[i];
    }
    if (late < 0.2f * peak)
      sure -= 2;
    for (int pass = 0; pass < 2; pass++) { // blur a little: beats fall between frames
      float q[5] = {0, 0, a[0], a[1], a[2]};
      for (int i = 0; i < m; i++) {
        a[i] = (q[0] + q[1] + q[2] + q[3] + q[4]) / 5;
        memmove(q, q + 1, 4 * sizeof(float));
        q[4] = i + 3 < m ? a[i + 3] : 0;
      }
    }
    float zero = corr(0);
    int best = 0;
    float score = 0, c = 0;
    if (zero > 1e-5f)
      for (int l = 33; l <= 100; l++) { // 60 to 180 beats a minute, around 115 preferred
        float o = log2f(l / 52.0f) / 0.8f, k = 0; // a real beat also fits 2, 3 and 4 beats apart
        for (int j = 1; j <= 4 && j * l < m - 100; j++)
          k += corr(j * l) / (l * 4 < m - 100 ? 4 : 3);
        float s = k * expf(-0.5f * o * o);
        if (period && fabsf(l - period) <= 0.05f * period)
          s *= 1.3f; // hold on to the tempo it already found
        if (s > score) {
          score = s;
          best = l;
          c = k / zero;
        }
      }
    strength = c;
    if (!best || c < (sure >= 3 ? 0.7f * BEAT_MIN : BEAT_MIN) || sure < 0) {
      if ((sure -= 1) <= 0)
        sure = 0, period = 0;
      return;
    }
    // four beats measure the tempo four times as exactly
    int l4 = 4 * best;
    float top = -1e9f;
    for (int l = 4 * best - 3; l <= 4 * best + 3 && l < m - 100; l++) {
      float k = corr(l);
      if (k > top) {
        top = k;
        l4 = l;
      }
    }
    float p = l4 / 4.0f;
    // a sudden other tempo must be seen twice
    if (period && fabsf(p - period) > 0.08f * period) {
      sure -= 2;
      if (sure > 0) {
        while (next < frames)
          next += period;
        return;
      }
      sure = 0;
    }
    period = p;
    sure = sure < 0 ? 0 : sure < 6 ? sure + 1 : 6;
    float most = -1e9f;
    int ph = 0;
    for (int o = 0; o < int(p + 0.5f); o++) {
      float s = 0, w = 1;
      for (float i = m - 1 - o; i >= m - 450 && i >= 0; i -= p, w *= 0.92f)
        s += w * a[int(i + 0.5f)];
      if (s > most) {
        most = s;
        ph = o;
      }
    }
    next = double(frames) - 1 - ph + p;
  }
};
