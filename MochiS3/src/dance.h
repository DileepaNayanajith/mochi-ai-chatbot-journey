#pragma once
// Dance mode (moves to the beat the microphone hears) and the focus timer (study, break,
// study ...). Both start by voice or from the phone page. Included by main.cpp.
#include "beat.h"

void chatStop(const char *why);
extern bool chat, byeAsked, byeReplied, recording, speaking;
extern uint32_t byeAt, replyDueAt;

// A chat would go on listening: let MOCHI finish its answer, then end the chat.
void chatEndsSoon() {
  if (!chat || byeAsked)
    return;
  byeAsked = true;
  byeReplied = false;
  byeAt = millis();
}

// ---------------------------------------------------------------- dance
#define DANCE_MAX_MS 900000   // rests after 15 minutes
#define DANCE_SILENT_MS 25000 // no music for this long: stops

static BeatFinder beat;
volatile bool danceOn = false, danceHear = false, danceReset = false;
static volatile float danceBpm = 0, danceStrength = 0;
static volatile int danceSure = 0;
uint32_t danceStarted = 0, danceHeardAt = 0;

// Microphone sound, from whichever task owns the microphone.
void danceFeed(const int32_t *in, int n) {
  if (!danceHear)
    return;
  if (danceReset) {
    beat.reset();
    danceReset = false;
  }
  static float dc = 0;
  uint32_t now = millis();
  for (int i = 0; i < n; i++) {
    float x = in[i] / 8192.0f;
    dc += (x - dc) * 0.002f;
    if (!beat.feed(x - dc))
      continue;
    danceSure = beat.sure;
    danceStrength = beat.strength;
    danceBpm = beat.period ? 6000 / beat.period : 0;
    if (beat.sure >= 3)
      faceDance(beat.period * 10, now + int32_t((beat.next - beat.frames) * 10) - (n - 1 - i) / 16);
    else if (!beat.period)
      faceDance(0, 0);
  }
}

void danceStop(const char *why) {
  if (!danceOn)
    return;
  Serial.printf("DANCE stops (%s)\n", why);
  danceOn = danceHear = false;
  danceBpm = danceSure = 0;
  faceDancing(false);
  setStatus(idleText());
}

void danceStart() {
  if (!danceOn)
    Serial.println("DANCE starts: listening for music");
  danceOn = true;
  danceHear = false;
  danceStarted = danceHeardAt = millis();
  inviteUntil = gameTouched = 0;
  faceGame(0, nullptr, nullptr, nullptr);
  faceWake();
  chatEndsSoon();
}

// Returns true while the button press belongs to the dance.
bool danceLoop(bool pressed, bool busy) {
  if (!danceOn)
    return false;
  if (pressed) {
    danceStop("button");
    return true;
  }
  if (busy) { // talking or ringing: hold still, then listen for the beat again
    if (danceHear) {
      danceHear = false;
      faceDancing(false);
    }
    danceHeardAt = millis();
    return false;
  }
  if (!danceHear) {
    danceBpm = danceSure = 0;
    danceReset = true;
    danceHear = true;
    faceDancing(true);
    setStatus("PLAY MUSIC");
  }
  static bool moving = false;
  bool now = danceSure >= 3 || (moving && danceBpm > 0);
  if (now)
    danceHeardAt = millis();
  if (now != moving) {
    moving = now;
    setStatus(now ? "DANCING" : "PLAY MUSIC");
  }
  static uint32_t logAt = 0;
  if (millis() - logAt > 2000) {
    logAt = millis();
    Serial.printf("DANCE %.1f bpm, strength %.2f, sure %d\n", danceBpm, danceStrength, danceSure);
  }
  if (millis() - danceHeardAt > DANCE_SILENT_MS)
    danceStop("no music");
  else if (millis() - danceStarted > DANCE_MAX_MS)
    danceStop("long enough");
  return false;
}

String danceTool(JsonVariantConst a) {
  if (!strcmp(a["action"] | "start", "stop")) {
    danceStop("asked");
    return "Mochi stopped dancing.";
  }
  danceStart();
  return "Mochi dances as soon as it hears the beat of music playing nearby. Say one very short sentence, then be quiet.";
}

String danceJson() {
  JsonDocument d;
  d["on"] = bool(danceOn);
  d["bpm"] = danceSure >= 3 ? int(danceBpm + 0.5f) : 0;
  String s;
  serializeJson(d, s);
  return s;
}

// ---------------------------------------------------------------- focus timer
struct Focus {
  uint8_t phase = 0; // 0 off, 1 study, 2 break
  int round = 0, rounds = 4, study = 25, rest = 5; // minutes
  uint32_t end = 0; // UTC
} focus;

void focusPhase(uint8_t phase) {
  focus.phase = phase;
  focus.end = phase ? utcNow() + 60 * (phase == 1 ? focus.study : focus.rest) : 0;
  focusEnd = focus.end;
  faceCalm(phase == 1);
  plansShow();
  Serial.printf("FOCUS phase %d, round %d of %d\n", phase, focus.round, focus.rounds);
}

void focusLoop() {
  if (!focus.phase || alertNow.active || utcNow() < focus.end)
    return;
  char round[24];
  snprintf(round, sizeof(round), "round %d of %d", focus.round, focus.rounds);
  if (focus.phase == 1 && focus.round >= focus.rounds) {
    focusPhase(0);
    alertStart("ALL DONE", "well done!", "The last study round is finished. Praise the person and say they can rest now.");
  } else if (focus.phase == 1) {
    focusPhase(2);
    alertStart("BREAK TIME", round, String("The study round is finished. Tell the person to take a ") + focus.rest + " minute break: stand up, stretch or drink water.");
  } else {
    focus.round++;
    focusPhase(1);
    snprintf(round, sizeof(round), "round %d of %d", focus.round, focus.rounds);
    alertStart("STUDY TIME", round, String("The break is over. Call the person back to study for ") + focus.study + " minutes, kindly.");
  }
}

void focusSkip() {
  if (focus.phase)
    focus.end = focusEnd = utcNow() + 3;
  plansShow();
}

String focusTool(JsonVariantConst a) {
  const char *act = a["action"] | "start";
  if (!strcmp(act, "stop")) {
    if (!focus.phase)
      return "The focus timer is not running.";
    focusPhase(0);
    return "The focus timer is stopped.";
  }
  if (!strcmp(act, "start")) {
    if (!utcNow())
      return "error: the clock is not set yet, try again in a minute";
    focus.study = constrain(a["minutes"] | 25, 1, 180);
    focus.rest = constrain(a["break_minutes"] | 5, 1, 60);
    focus.rounds = constrain(a["rounds"] | 4, 1, 12);
    focus.round = 1;
    danceStop("study time");
    inviteUntil = gameTouched = 0;
    faceGame(0, nullptr, nullptr, nullptr);
    focusPhase(1);
    chatEndsSoon();
  }
  if (!focus.phase)
    return "The focus timer is not running.";
  uint32_t now = utcNow(), left = focus.end > now ? focus.end - now : 0;
  char b[240];
  snprintf(b, sizeof(b), "%s, round %d of %d, %u min %u s left. Study %d min, break %d min. Mochi stays quiet while the "
           "person studies and calls them for each break.", focus.phase == 1 ? "Studying" : "Break", focus.round, focus.rounds,
           unsigned(left / 60), unsigned(left % 60), focus.study, focus.rest);
  return b;
}

String focusJson(const String &error) {
  JsonDocument d;
  uint32_t now = utcNow();
  d["phase"] = focus.phase;
  d["left"] = focus.end > now ? focus.end - now : 0;
  d["round"] = focus.round;
  d["rounds"] = focus.rounds;
  if (error.startsWith("error"))
    d["error"] = "MOCHI's clock is not set yet. It needs the home Wi-Fi once.";
  String s;
  serializeJson(d, s);
  return s;
}

// ---------------------------------------------------------------- phone page
void webExtras() {
  web.on("/dance", [] {
    String act = web.arg("do");
    if (act == "start") {
      gameFocus();
      danceStart();
    } else if (act == "stop")
      danceStop("phone");
    web.send(200, "application/json", danceJson());
  });
  web.on("/focus", [] {
    String act = web.arg("do"), out;
    if (act == "start" || act == "stop") {
      gameFocus();
      JsonDocument a;
      a["action"] = act;
      if (web.arg("m").length()) {
        a["minutes"] = web.arg("m").toInt();
        a["break_minutes"] = web.arg("b").toInt();
        a["rounds"] = web.arg("r").toInt();
      }
      out = focusTool(a.as<JsonVariantConst>());
    }
    web.send(200, "application/json", focusJson(out));
  });
}
