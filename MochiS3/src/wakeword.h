#pragma once
// Offline "Jarvis" wake word using Espressif esp-sr WakeNet (wn9_jarvis_tts).
// Only built in the mochi_ww environment (Arduino 3+/ESP-IDF 5+). The model
// lives in the "model" flash partition (see tools/flash_wakeword_model.sh).
#if MOCHI_WAKE_WORD
#include <esp_heap_caps.h>
#include "esp_wn_iface.h"
#include "esp_wn_models.h"
#include "model_path.h"

#define WAKE_THRESHOLD 0.50f

static const esp_wn_iface_t *wn = nullptr;
static model_iface_data_t *wnData = nullptr;
static int16_t *wnBuf = nullptr;
static int wnChunk = 0, wnFill = 0;
static const char *wnWord = "?";

bool wakeBegin() {
  srmodel_list_t *models = esp_srmodel_init("model");
  if (!models || models->num <= 0) {
    Serial.println("WAKE: no model found in the 'model' partition (flash srmodels.bin)");
    return false;
  }
  char *name = esp_srmodel_filter(models, ESP_WN_PREFIX, nullptr);
  if (!name) {
    Serial.println("WAKE: no WakeNet model in srmodels.bin");
    return false;
  }
  wn = esp_wn_handle_from_name(name);
  wnData = wn ? wn->create(name, DET_MODE_95) : nullptr;
  if (!wnData) {
    Serial.printf("WAKE: could not create %s\n", name);
    return false;
  }
  wnChunk = wn->get_samp_chunksize(wnData);
  wnBuf = (int16_t *)heap_caps_malloc(wnChunk * sizeof(int16_t), MALLOC_CAP_INTERNAL);
  wnWord = wn->get_word_name(wnData, 1);
  // The model's default (0.627) missed accented or slow "Jarvis"; see README.
  wn->set_det_threshold(wnData, WAKE_THRESHOLD, 1);
  Serial.printf("WAKE: %s ready, word '%s', %d Hz, chunk %d, threshold %.3f\n", name, wnWord,
                wn->get_samp_rate(wnData), wnChunk, wn->get_det_threshold(wnData, 1));
  return wnBuf != nullptr;
}

// Feed 16 kHz mono samples. Returns true when the wake word is detected.
bool wakeFeed(const int16_t *pcm, int n) {
  if (!wnData)
    return false;
  bool hit = false;
  for (int i = 0; i < n; i++) {
    wnBuf[wnFill++] = pcm[i];
    if (wnFill == wnChunk) {
      wnFill = 0;
      if (wn->detect(wnData, wnBuf) == WAKENET_DETECTED)
        hit = true;
    }
  }
  return hit;
}

// Note: wn->clean() crashes with this wn9 model in esp-sr 2.6.2, so only the
// local buffer is reset; the main loop ignores re-triggers for a short time.
void wakeReset() { wnFill = 0; }

void wakeSetThreshold(float t) {
  if (wnData && t > 0.3f && t < 0.99f) {
    wn->set_det_threshold(wnData, t, 1);
    Serial.printf("WAKE threshold %.3f\n", wn->get_det_threshold(wnData, 1));
  }
}
#endif
