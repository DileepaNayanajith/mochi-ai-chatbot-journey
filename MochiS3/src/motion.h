#pragma once
#include <string.h>
enum Mood { Calm, Joy, Sad, Wow, Curious, No, Yes };
inline Mood mood(const char *s) {
  if (!strcmp(s, "happy") || !strcmp(s, "laughing") || !strcmp(s, "funny") ||
      !strcmp(s, "loving"))
    return Joy;
  if (!strcmp(s, "sad") || !strcmp(s, "crying") || !strcmp(s, "embarrassed"))
    return Sad;
  if (!strcmp(s, "surprised") || !strcmp(s, "shocked"))
    return Wow;
  if (!strcmp(s, "confused") || !strcmp(s, "thinking") || !strcmp(s, "curious"))
    return Curious;
  if (!strcmp(s, "shake") || !strcmp(s, "angry"))
    return No;
  if (!strcmp(s, "nod"))
    return Yes;
  return Calm;
}
// Absolute 50 Hz ticks. Center 307 (~1.5 ms). Never accept remote raw angles.
inline int target(Mood m, unsigned ms, bool tilt) {
  if (ms >= 1450)
    return 307;
  if (!tilt)
    return 307 + (m == No        ? (ms < 280   ? 25
                                    : ms < 620 ? -25
                                    : ms < 900 ? 18
                                               : 0)
                  : m == Curious ? 19
                                 : 0);
  switch (m) {
  case Joy:
    return 307 + ((ms / 240) % 2 ? 14 : -14);
  case Yes:
    return 307 + (ms < 420 ? 18 : ms < 760 ? -10 : 0);
  case Sad:
    return 325;
  case Wow:
    return 287;
  case Curious:
    return 296;
  default:
    return 307;
  }
}
