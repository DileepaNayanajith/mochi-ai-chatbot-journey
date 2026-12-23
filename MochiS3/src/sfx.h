#pragma once
// Plays MOCHI's noises (sounds.h) from a small task, so the button, the network
// and the head keep working meanwhile. Included by main.cpp after speakerSample().
// Only the main loop calls these functions.
#include "sounds.h"

static volatile Sound sfxNow = SND_NONE;
static volatile bool sfxBusy = false, sfxHalt = false;

static void sfxTask(void *) {
  static int16_t buf[240 * 2];
  static SoundGen gen;
  for (;;) {
    if (!sfxBusy) {
      vTaskDelay(pdMS_TO_TICKS(10));
      continue;
    }
    gen.start(sfxNow, spkRate);
    while (!gen.done() && !sfxHalt) {
      for (int i = 0; i < 240; i++)
        buf[2 * i] = buf[2 * i + 1] = speakerSample(gen.next());
      spkWrite(buf, sizeof(buf), 200);
    }
    sfxBusy = false;
  }
}

bool sfxBegin() {
  return xTaskCreatePinnedToCore(sfxTask, "sfx", 4096, nullptr, 3, nullptr, 0) == pdPASS;
}

void sfxStop() {
  sfxHalt = true;
  for (int i = 0; i < 60 && sfxBusy; i++)
    delay(5);
}

void sfxPlay(Sound s) {
  if (s >= SND_COUNT || !audioOk)
    return;
  sfxStop();
  sfxNow = s;
  sfxHalt = false;
  sfxBusy = true;
}

// Speech waits for a noise that is still playing (at most about 1.5 s).
void sfxWait() {
  for (int i = 0; i < 400 && sfxBusy; i++)
    delay(5);
}
