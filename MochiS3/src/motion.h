#pragma once
// Pure gesture logic: no Arduino dependencies, so tests/motion.cpp can run it
// on the host. Poses are offsets from neutral in PCA9685 ticks at 50 Hz
// (1 tick = 4.88 us, roughly 0.44 degree on a typical 180 degree servo).
// Positive pan turns the head to the robot's left, positive tilt raises it.
#include <math.h>
#include <stdint.h>
#include <string.h>

#define SERVO_CENTER 307 // ~1.5 ms pulse
#define PAN_LIMIT 100    // +/- ~44 degrees (1.0-2.0 ms pulse)
#define TILT_LIMIT 60    // +/- ~26 degrees
#define LOOK_PAN 100
#define LOOK_TILT 60
#define GESTURE_SCALE 1.5f // keyframe amplitude multiplier

enum Gesture {
  G_NEUTRAL,
  G_HAPPY,
  G_EXCITED,
  G_SAD,
  G_ANGRY,
  G_SURPRISED,
  G_CURIOUS,
  G_CONFUSED,
  G_THINKING,
  G_LISTENING,
  G_SPEAKING,
  G_SLEEPY,
  G_LOVE,
  G_NOD,
  G_SHAKE,
  G_CRYING,
  G_LAUGHING,
  G_DISGUSTED,
  G_SULKY,
  G_BURP,
  G_SNEEZE,
  G_HICCUP,
  G_YAWN,
  G_COUNT
};

static const char *const GESTURE_NAMES[G_COUNT] = {
    "neutral",   "happy",    "excited",  "sad",      "angry",
    "surprised", "curious",  "confused", "thinking", "listening",
    "speaking",  "sleepy",   "love",     "nod",      "shake",    "crying",
    "laughing",  "disgusted", "sulky",   "burp",     "sneeze",
    "hiccup",    "yawn"};

struct Key {
  uint16_t t;
  int8_t pan, tilt;
};
struct Pose {
  int pan, tilt;
};

struct GestureDef {
  const Key *keys;
  uint8_t count;
  bool loop;       // repeats while it is the active base state
  uint16_t holdMs; // how long the final pose and eyes stay afterwards
};

static const Key kNeutral[] = {{0, 0, 0}};
static const Key kHappy[] = {{0, 0, 0}, {220, 0, 10}, {440, 0, -2}, {660, 0, 10}, {900, 0, 4}};
static const Key kExcited[] = {{0, 0, 0},    {150, 8, 14}, {300, -8, 2},  {450, 8, 14},
                               {600, -8, 2}, {780, 0, 12}, {1050, 0, 5}};
static const Key kSad[] = {{0, 0, 0}, {600, -2, -8}, {1600, -6, -22}};
static const Key kAngry[] = {{0, 0, -6},     {180, 12, -10}, {360, -12, -10},
                             {540, 10, -10}, {720, -8, -10}, {920, 0, -8}};
static const Key kSurprised[] = {{0, 0, 0}, {160, 0, 18}, {800, 0, 16}, {1200, 0, 6}};
static const Key kCurious[] = {{0, 0, 0}, {550, 18, 8}, {1100, 16, 10}};
static const Key kConfused[] = {{0, 0, 0},     {400, -15, 4}, {850, -15, 4},
                                {1250, 15, 4}, {1700, 15, 4}, {2100, 0, 2}};
static const Key kThinking[] = {{0, -12, 12}, {1400, -8, 15}, {2800, -12, 12}};
static const Key kListening[] = {{0, 0, 6}, {1600, 4, 8}, {3200, -4, 8}, {4800, 0, 6}};
static const Key kSpeaking[] = {{0, 0, 2}, {420, 2, 6}, {840, -2, 2}, {1260, 1, 6}, {1700, 0, 2}};
static const Key kSleepy[] = {{0, 0, 0}, {1500, 0, -18}, {1900, 0, -9}, {3300, 0, -24}};
static const Key kLove[] = {{0, 0, 4}, {500, 10, 8}, {1000, -10, 8}, {1500, 10, 8}, {2000, 0, 6}};
static const Key kNod[] = {{0, 0, 0},     {220, 0, -16}, {440, 0, 8},
                           {660, 0, -14}, {880, 0, 4},   {1100, 0, 0}};
static const Key kShake[] = {{0, 0, 0},     {220, 22, 0},  {470, -22, 0},
                             {720, 18, 0},  {970, -14, 0}, {1200, 0, 0}};
// Head hangs and sobs; bounces with laughter; turns away in disgust or in a sulk.
static const Key kCrying[] = {{0, 0, 0},     {500, 0, -20},  {750, 0, -14}, {1000, 0, -21},
                              {1250, 0, -14}, {1500, 0, -21}, {2000, 0, -18}};
static const Key kLaughing[] = {{0, 0, 0},    {160, -3, 14}, {320, 3, 5},  {480, -3, 14}, {640, 3, 5},
                                {800, -3, 13}, {960, 3, 5},   {1250, 0, 8}};
static const Key kDisgusted[] = {{0, 0, 0},      {350, 20, 6},   {700, 24, 8},  {950, 18, 6},
                                 {1200, 26, 8}, {2200, 20, 4}};
static const Key kSulky[] = {{0, 0, 0}, {300, 0, 6}, {1100, 40, -8}};
static const Key kBurp[] = {{0, 0, 0}, {350, 0, -8}, {600, 0, 12}, {1100, 0, 10}, {1500, 0, 0}};
static const Key kSneeze[] = {{0, 0, 0},   {250, 0, 8},    {450, 0, 6},  {750, 0, 18},
                              {900, 0, 18}, {1130, 0, -18}, {1500, 0, 0}};
static const Key kHiccup[] = {{0, 0, 0},   {130, 0, 9},  {320, 0, 0}, {800, 0, 0},
                              {930, 0, 10}, {1150, 0, 0}};
static const Key kYawn[] = {{0, 0, 0}, {600, 0, 16}, {1100, 0, 16}, {1900, 0, -6}, {2400, 0, 0}};

#define DEF(k, l, h) {k, uint8_t(sizeof(k) / sizeof(Key)), l, h}
static const GestureDef GESTURES[G_COUNT] = {
    DEF(kNeutral, false, 0),    DEF(kHappy, false, 3500),    DEF(kExcited, false, 3500),
    DEF(kSad, false, 6000),     DEF(kAngry, false, 3500),    DEF(kSurprised, false, 2500),
    DEF(kCurious, false, 3500), DEF(kConfused, false, 3000), DEF(kThinking, true, 0),
    DEF(kListening, true, 0),   DEF(kSpeaking, true, 0),     DEF(kSleepy, false, 60000),
    DEF(kLove, false, 4000),    DEF(kNod, false, 1200),      DEF(kShake, false, 1200),
    DEF(kCrying, false, 3500),  DEF(kLaughing, false, 2500), DEF(kDisgusted, false, 2500),
    DEF(kSulky, false, 4000),   DEF(kBurp, false, 1200),     DEF(kSneeze, false, 1200),
    DEF(kHiccup, false, 900),   DEF(kYawn, false, 600)};
#undef DEF

inline uint16_t gestureLength(Gesture g) {
  const GestureDef &d = GESTURES[g];
  return d.keys[d.count - 1].t;
}

inline int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

inline Pose clampPose(Pose p) {
  return {clampi(p.pan, -PAN_LIMIT, PAN_LIMIT), clampi(p.tilt, -TILT_LIMIT, TILT_LIMIT)};
}

inline int lerpRound(int a, int b, float u) {
  float v = a + (b - a) * u;
  return int(v >= 0 ? v + 0.5f : v - 0.5f);
}

// Smoothstep interpolation between keyframes (eases in and out).
inline Pose gesturePose(Gesture g, uint32_t ms) {
  if (int(g) < 0 || g >= G_COUNT)
    g = G_NEUTRAL;
  const GestureDef &d = GESTURES[g];
  uint32_t len = d.keys[d.count - 1].t;
  if (d.loop && len)
    ms %= len;
  if (d.count == 1 || ms >= len)
    return clampPose({lerpRound(0, d.keys[d.count - 1].pan, GESTURE_SCALE),
                      lerpRound(0, d.keys[d.count - 1].tilt, GESTURE_SCALE)});
  uint8_t i = 1;
  while (i < d.count - 1 && d.keys[i].t <= ms)
    i++;
  const Key &a = d.keys[i - 1], &b = d.keys[i];
  float u = float(ms - a.t) / float(b.t - a.t);
  u = u * u * (3 - 2 * u);
  return clampPose({lerpRound(0, lerpRound(a.pan, b.pan, u), GESTURE_SCALE),
                    lerpRound(0, lerpRound(a.tilt, b.tilt, u), GESTURE_SCALE)});
}

// Head pose for dancing. beats counts beats and parts of beats; the head is lowest, or
// farthest to a side, on the beat. The move changes every 8 beats.
inline Pose dancePose(float beats) {
  const float TAU = 6.2831853f;
  float nod = -cosf(TAU * beats), sway = cosf(TAU / 2 * beats), turn = sinf(TAU / 8 * beats);
  float pan = 0, tilt = 0;
  switch (int(beats / 8) % 4) {
  case 0: tilt = 4 + 13 * nod; break;
  case 1: pan = 30 * sway; tilt = 6; break;
  case 2: pan = 24 * sway; tilt = 4 + 10 * nod; break;
  default: pan = 36 * turn; tilt = 4 + 12 * nod; break;
  }
  return clampPose({int(lroundf(pan)), int(lroundf(tilt))});
}

// Rate limiter: move at most maxStep ticks toward target per update.
inline int approach(int cur, int target, int maxStep) {
  return cur + clampi(target - cur, -maxStep, maxStep);
}

// Map a gesture name, or an official XiaoZhi llm emotion, to a gesture.
// Returns false (and G_NEUTRAL) for unknown strings.
inline bool gestureFromName(const char *s, Gesture &out) {
  out = G_NEUTRAL;
  if (!s)
    return false;
  for (int i = 0; i < G_COUNT; i++)
    if (!strcmp(s, GESTURE_NAMES[i])) {
      out = Gesture(i);
      return true;
    }
  static const struct {
    const char *name;
    Gesture g;
  } alias[] = {{"friendly", G_HAPPY},   {"nods", G_NOD},   {"funny", G_HAPPY},       {"silly", G_EXCITED},
               {"winking", G_HAPPY},      {"confident", G_HAPPY},   {"delicious", G_HAPPY},
               {"cool", G_HAPPY},         {"relaxed", G_NEUTRAL},   {"sulking", G_SULKY},
               {"embarrassed", G_SAD},    {"concerned", G_SAD},     {"loving", G_LOVE},
               {"kissy", G_LOVE},         {"shocked", G_SURPRISED}, {"agree", G_NOD},
               {"agreement", G_NOD},      {"yes", G_NOD},           {"disagree", G_SHAKE},
               {"disagreement", G_SHAKE}, {"no", G_SHAKE},
               {"disgust", G_DISGUSTED},  {"burping", G_BURP}};
  for (auto &a : alias)
    if (!strcmp(s, a.name)) {
      out = a.g;
      return true;
    }
  return false;
}

enum LookDir {
  LOOK_CENTER,
  LOOK_LEFT,
  LOOK_RIGHT,
  LOOK_UP,
  LOOK_DOWN,
  LOOK_UP_LEFT,
  LOOK_UP_RIGHT,
  LOOK_DOWN_LEFT,
  LOOK_DOWN_RIGHT,
  LOOK_COUNT,
  LOOK_BAD = LOOK_COUNT
};
static const char *const LOOK_NAMES[LOOK_COUNT] = {
    "center",  "left",      "right",      "up",        "down",
    "up_left", "up_right",  "down_left",  "down_right"};
static const int8_t LOOK_POSES[LOOK_COUNT][2] = {
    {0, 0},          {LOOK_PAN, 0},          {-LOOK_PAN, 0},
    {0, LOOK_TILT},  {0, -LOOK_TILT},        {LOOK_PAN, LOOK_TILT},
    {-LOOK_PAN, LOOK_TILT}, {LOOK_PAN, -LOOK_TILT}, {-LOOK_PAN, -LOOK_TILT}};

inline LookDir lookFromName(const char *s) {
  if (!s)
    return LOOK_BAD;
  char b[16];
  int n = 0;
  for (; s[n] && n < 15; n++) // accept "up left", "up-left", "upleft"
    b[n] = (s[n] == ' ' || s[n] == '-') ? '_' : s[n];
  b[n] = 0;
  if (!strcmp(b, "centre") || !strcmp(b, "forward"))
    return LOOK_CENTER;
  for (int i = 0; i < LOOK_COUNT; i++)
    if (!strcmp(b, LOOK_NAMES[i]))
      return LookDir(i);
  return LOOK_BAD;
}
inline Pose lookPose(LookDir d) {
  if (d >= LOOK_COUNT)
    d = LOOK_CENTER;
  return {LOOK_POSES[d][0], LOOK_POSES[d][1]};
}
