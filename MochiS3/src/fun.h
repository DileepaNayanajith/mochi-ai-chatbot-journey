#pragma once
// MOCHI's temper (sulking and cheering up), noises for the moods, the "left or
// right?" game and small funny moments. Included by main.cpp; the rules
// themselves are in play.h, which is tested on the host.
#include "play.h"

void abortSpeaking();
void chatStop(const char *why);
void listen(bool start, bool autoMode = false);

// ---------------------------------------------------------------- noises
bool replySound = false; // XiaoZhi: the current reply has started to sound
bool voiceOn() { return speaking && (gemini || replySound); }

static Sound sfxNext = SND_NONE; // waits until nobody is talking
static uint32_t sfxNextAt = 0;
#define SFX_KEEP_MS 20000

// Plays now, or as soon as nobody talks. keep = false: now or never.
void sfxAsk(Sound s, bool keep = true) {
  if (s == SND_NONE)
    return;
  if (!recording && !voiceOn()) {
    sfxNext = SND_NONE;
    sfxPlay(s);
  } else if (keep) {
    sfxNext = s;
    sfxNextAt = millis();
  }
}

void sfxLoop() {
  if (sfxNext == SND_NONE)
    return;
  if (millis() - sfxNextAt > SFX_KEEP_MS)
    sfxNext = SND_NONE;
  else if (!recording && !voiceOn())
    sfxAsk(sfxNext);
}

Sound gestureSound(Gesture g) {
  switch (g) {
  case G_ANGRY: return SND_ANGRY;
  case G_SAD: return SND_SAD;
  case G_CRYING: return SND_CRYING;
  case G_LAUGHING: return SND_LAUGHING;
  case G_DISGUSTED: return SND_DISGUSTED;
  case G_SULKY: return SND_SULK;
  case G_BURP: return SND_BURP;
  case G_SNEEZE: return SND_SNEEZE;
  case G_HICCUP: return SND_HICCUP;
  case G_YAWN: return SND_YAWN;
  default: return SND_NONE;
  }
}

Temper temper;

// A reaction with its noise. The AI often reports one feeling twice (a tool
// call and an emotion event), so its noises are not repeated within 10 s.
void moodReact(Gesture g, Source src) {
  static Gesture last = G_NEUTRAL;
  static uint32_t lastAt = 0;
  // Still sulking: MOCHI does not show it is pleased yet.
  if (temper.sulking && src != SRC_LOCAL &&
      (g == G_HAPPY || g == G_EXCITED || g == G_LOVE || g == G_LAUGHING))
    return faceReact(G_SULKY, src);
  faceReact(g, src);
  if (src != SRC_LOCAL && g == last && millis() - lastAt < 10000)
    return;
  last = g;
  lastAt = millis();
  sfxAsk(gestureSound(g));
}

// ---------------------------------------------------------------- temper
static bool turnRude = false, turnKind = false; // counted once per turn

void moodChanged(MoodChange c) {
  static const char *const NAMES[] = {"same", "angry", "sulking", "softer", "cheered up", "calmed down"};
  if (c == MOOD_SAME)
    return;
  Serial.printf("MOOD %s (level %d)\n", NAMES[c], temper.level);
  faceSulk(temper.sulking);
  switch (c) {
  case MOOD_ANGRY: moodReact(G_ANGRY, SRC_LOCAL); break;
  case MOOD_SULK: moodReact(G_SULKY, SRC_LOCAL); break;
  case MOOD_SOFTER: faceReact(G_CURIOUS, SRC_LOCAL); break; // peeks back
  case MOOD_CHEER:
    faceReact(G_EXCITED, SRC_LOCAL);
    sfxAsk(SND_CHEER);
    break;
  default: break;
  }
}

void moodRude() {
  if (turnRude)
    return;
  turnRude = true;
  moodChanged(temper.annoy(millis()));
}
void moodKind() {
  if (turnKind)
    return;
  turnKind = true;
  moodChanged(temper.kind(millis()));
}

static bool hasAny(const String &t, const char *const *words, int n) {
  for (int i = 0; i < n; i++)
    if (uint8_t(words[i][0]) < 128 ? hasWord(t, words[i]) : t.indexOf(words[i]) >= 0)
      return true;
  return false;
}

// Clear insults and kind words, as the speech-to-text writes them. Everything
// else is left to the AI, which calls the "treated" tool.
void moodWords(const char *text) {
  String t = text;
  t.toLowerCase();
  t.replace("’", "'");
  static const char *const RUDE[] = {"shut up", "stupid robot", "you are stupid", "you're stupid", "bad robot",
                                     "i hate you", "ugly robot", "you are ugly", "you're ugly", "useless robot",
                                     "you are useless", "you're useless", "you are annoying", "you're annoying",
                                     "කට වහ", "මෝඩ රොබෝ", "මෝඩයා"};
  static const char *const KIND[] = {"i'm sorry", "i am sorry", "sorry mochi", "so sorry", "forgive me", "good robot",
                                     "i love you", "love you mochi", "nice robot", "you are cute", "you're cute",
                                     "you are the best", "you're the best", "සමාවෙන්න", "සමාව දෙන්න", "ආදරෙයි"};
  if (hasAny(t, RUDE, sizeof(RUDE) / sizeof(RUDE[0])))
    moodRude();
  else if (hasAny(t, KIND, sizeof(KIND) / sizeof(KIND[0])))
    moodKind();
}

static const char TREATED_DESC[] =
    "Tell Mochi how the person just treated it. Call with 'badly' when they insult, tease or annoy Mochi, "
    "and with 'kindly' when they apologize to Mochi, praise it or are loving to it. Not for ordinary talk. "
    "Mochi starts to sulk when treated badly twice, and cheers up when treated kindly. "
    "The result says how Mochi feels now: speak in that mood.";
static const char *const TREATED[] = {"badly", "kindly"};

String moodText() {
  return temper.sulking ? "You are sulking: answer in a few grumpy words until the person is kind or says sorry."
         : temper.level ? "You are a little annoyed."
                        : "You are in a good mood.";
}
String moodTool(const char *how) {
  bool was = temper.sulking;
  if (!strcmp(how, "badly"))
    moodRude();
  else if (!strcmp(how, "kindly"))
    moodKind();
  else
    return "error: use badly or kindly";
  return was && !temper.sulking ? "You are happy again! Forgive the person warmly." : moodText();
}

// Counts button presses; true when this one was one poke too many.
bool moodPoke() {
  if (!temper.poke(millis()))
    return false;
  Serial.println("MOOD poked too much");
  if (speaking)
    abortSpeaking();
  if (chat || recording)
    chatStop("annoyed");
  moodChanged(temper.annoy(millis()));
  return true;
}

// ---------------------------------------------------------------- left or right?
Guess guess;
Taps taps;

void guessShow() {
  GuessView v;
  v.phase = guess.phase == GP_REACT ? 0 : guess.phase; // the eyes react
  v.picture = guess.picture;
  v.side = guess.side;
  v.picked = guess.picked;
  v.round = guess.round;
  v.score = guess.score;
  faceGuess(v);
}

void guessEnter() { // called whenever the phase has changed
  switch (guess.phase) {
  case GP_SHOW:
    faceLook(LOOK_CENTER);
    break;
  case GP_SHUFFLE:
    sfxAsk(SND_SHUFFLE, false);
    break;
  case GP_REVEAL: // the person's left is MOCHI's right
    faceLook(guess.side ? LOOK_LEFT : LOOK_RIGHT);
    sfxAsk(guess.won() ? SND_RIGHT_GUESS : SND_WRONG_GUESS);
    Serial.printf("GUESS round %d: %s, it was %s (%d right)\n", guess.round, guess.won() ? "right" : "wrong",
                  guess.side ? "right" : "left", guess.score);
    break;
  case GP_REACT: // a wrong guess makes MOCHI laugh
    if (guess.won())
      faceReact(G_EXCITED, SRC_LOCAL);
    else
      moodReact(G_LAUGHING, SRC_LOCAL);
    break;
  case GP_OVER:
    Serial.printf("GUESS over: %d of %d\n", guess.score, guess.round);
    sfxAsk(guess.score >= 3 ? SND_CHEER : SND_LAUGHING);
    break;
  default:
    break;
  }
  guessShow();
}

void guessStop() {
  if (guess.phase == GP_OFF)
    return;
  guess.phase = GP_OFF;
  guessShow();
}

void guessStart() {
  faceGame(0, nullptr, nullptr, nullptr);
  taps.reset();
  guess.start(esp_random(), PICTURES, millis());
  Serial.println("GUESS started: one tap = left, two taps = right");
  guessEnter();
}

static const char GUESS_DESC[] =
    "Play the 'left or right?' game: Mochi shows a picture in its eyes, hides it behind one eye, and the "
    "person guesses which eye. Call with 'start' when they want this guessing game, with 'left' or 'right' "
    "when they answer, and 'stop' to end it. Never guess for them. Say only what the result tells you.";
static const char *const GUESS_CHOICES[] = {"start", "left", "right", "stop"};

String guessTool(const char *choice) {
  String pic = PICTURE_NAMES[guess.picture];
  if (!strcmp(choice, "start")) {
    if (!guess.running())
      guessStart();
    return "Game on, 5 rounds. Ask: where does the " + String(PICTURE_NAMES[guess.picture]) +
           " hide, left or right? They can say it, or tap once for left and twice for right.";
  }
  if (!strcmp(choice, "stop")) {
    guessStop();
    return "The game has ended.";
  }
  bool right = !strcmp(choice, "right");
  if (!right && strcmp(choice, "left"))
    return "error: use start, left, right or stop";
  if (!guess.running())
    return "No game is running. Call start first.";
  if (guess.answer(right, millis()))
    guessEnter();
  String r = String(guess.won() ? "Correct! " : "Wrong! ") + "The " + pic + " was on the " +
             (guess.side ? "right" : "left") + ". Score: " + guess.score + " of " + guess.round + ". ";
  return r + (guess.round < GUESS_ROUNDS ? "The next round starts by itself: ask left or right again."
                                         : "That was the last round. Say the final score.");
}

// Runs the game; true when it used up this button event.
bool guessLoop(bool pressed, bool released) {
  if (guess.phase == GP_OFF)
    return false;
  if (guess.phase == GP_WAIT && (speaking || replyDueAt || (recording && !chat)))
    guess.at = millis(); // someone is talking: keep waiting
  if (guess.tick(esp_random(), PICTURES, millis())) {
    if (guess.phase == GP_WAIT)
      taps.reset();
    guessEnter();
  }
  if (!guess.running())
    return false;
  if (recording && !chat) // hold-to-talk or "Jarvis" turn: the button belongs to it
    return false;
  if (guess.phase != GP_WAIT)
    return pressed || released;
  TapResult t = taps.update(pressed, released, millis());
  if (t == TAP_HOLD && ready && !chat) { // hold: talk to MOCHI as usual
    if (speaking)
      abortSpeaking();
    playTone(1320, 70, 8000); // "speak now"
    listen(true);
    talkStart = millis() - 600; // so the release ends the turn, not a short tap
    return true;
  }
  if (t == TAP_LEFT || t == TAP_RIGHT) {
    if (speaking)
      abortSpeaking();
    if (recording) { // open chat: pause listening while the answer is shown
      if (gemini)
        ws.sendTXT("{\"realtimeInput\":{\"audioStreamEnd\":true}}");
      recording = autoTurn = false;
      faceBase(B_IDLE);
      setStatus("CHAT");
    }
    chatHeardAt = millis();
    chatResumeAt = millis() + 2500;
    if (guess.answer(t == TAP_RIGHT, millis()))
      guessEnter();
  }
  return pressed || released;
}

// ---------------------------------------------------------------- funny moments
// Once in a while, some minutes after the last conversation, MOCHI burps,
// hiccups, sneezes or yawns by itself. Only by day, and never while sulking.
void funnyLoop(bool busy) {
  static uint32_t quietAt = 0, dueMs = 0;
  if (busy || !quietAt) {
    quietAt = millis();
    dueMs = 90000 + esp_random() % 150000;
    if (esp_random() % 2)
      dueMs = 0; // not every time
    return;
  }
  if (!dueMs || millis() - quietAt < dueMs)
    return;
  dueMs = 0; // once per quiet period
  uint32_t now = utcNow();
  int hour = now ? toLocal(now).hour : -1;
  if (temper.sulking || hour < 8 || hour >= 21)
    return;
  static const Gesture FUNNY[] = {G_BURP, G_HICCUP, G_SNEEZE, G_YAWN, G_BURP};
  moodReact(FUNNY[esp_random() % 5], SRC_LOCAL);
}

void moodLoop() {
  moodChanged(temper.tick(millis()));
  sfxLoop();
}
