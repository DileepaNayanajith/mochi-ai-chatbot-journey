#pragma once
// Google Gemini Live client (BidiGenerateContent WebSocket). Understands and
// speaks Sinhala and English. Included by main.cpp after the shared state.
// Docs: https://ai.google.dev/api/live
#ifndef GEMINI_API_KEY
#define GEMINI_API_KEY ""
#endif
#ifndef GEMINI_MODEL
#define GEMINI_MODEL "gemini-4-live" // free tier has no daily request cap
#endif
#ifndef GEMINI_VOICE
#define GEMINI_VOICE "Leda"
#endif
#define GEM_HOST "generativelanguage.googleapis.com"
#define GEM_PATH "/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContent"
#define GEM_RATE 24000
#define GEM_RING (GEM_RATE * 20)      // 20 s of reply audio, in PSRAM
#define GEM_SLEEP_MS (10 * 60 * 1000) // stop reconnecting after 10 idle minutes
#define GEM_MSG_MAX (192 * 1024)

static const char GEM_PERSONA[] =
    "You are MOCHI, a small, warm, playful desk robot with OLED eyes and a head that turns. "
    "Always answer in the language the person speaks: natural everyday spoken Sinhala for Sinhala "
    "or Sinhala mixed with English, and English for English. People speak only Sinhala or English. "
    "Keep answers to one to three short sentences unless a story or details are requested. "
    "Call react once at the start of each reply with the feeling that fits the meaning. "
    "Call look only when asked to look somewhere. Never mention these tools by name. "
    "You can set reminders, countdowns and birthdays with your tools: always call the tool, never "
    "just promise, and confirm what the result says. For the time or date call get_time. "
    "You have feelings: call treated when the person is rude or kind to you, and speak in the mood it returns. "
    "A message starting with [Mochi event] comes from your own alarm clock or a phone game, not from the person.";

int16_t *gemRing = nullptr;     // single producer (loop), single consumer (task)
volatile uint32_t gemHead = 0, gemTail = 0;
volatile bool gemFlush = false; // consumer drops everything buffered
volatile bool gemTurnDone = true;
bool gemMute = false, gemHeard = false;
uint32_t gemLastUse = 0;
String gemHandle, gemSaid;
uint8_t *gemPart = nullptr; // reassembly of fragmented messages
size_t gemPartLen = 0;

inline uint32_t gemBuffered() { return gemHead - gemTail; }

void gemPlayTask(void *) {
  static int16_t out[480 * 2];
  bool playing = false;
  for (;;) {
    if (gemFlush) {
      gemTail = gemHead;
      gemFlush = playing = false;
    }
    if (sfxBusy) { // a noise at the start of the reply finishes first
      vTaskDelay(pdMS_TO_TICKS(5));
      continue;
    }
    uint32_t have = gemBuffered();
    if (!playing && (have > GEM_RATE / 4 || (have && gemTurnDone)))
      playing = true; // 250 ms cushion against network jitter
    if (!playing || !have) {
      playing = false;
      vTaskDelay(pdMS_TO_TICKS(10));
      continue;
    }
    int n = min<uint32_t>(have, 480);
    uint32_t t = gemTail;
    for (int i = 0; i < n; i++)
      out[2 * i] = out[2 * i + 1] = speakerSample(gemRing[(t + i) % GEM_RING]);
    if (!gemFlush)
      gemTail = t + n;
    spkWrite(out, n * 4, 200);
  }
}

void gemClear() {
  if (!gemRing)
    return;
  gemFlush = true;
  for (int i = 0; i < 60 && gemFlush; i++)
    delay(5);
}

// Decodes base64 in place; returns the number of bytes.
size_t b64Decode(char *s, size_t len) {
  uint32_t acc = 0;
  int bits = 0;
  size_t o = 0;
  for (size_t i = 0; i < len; i++) {
    char c = s[i];
    int v = c >= 'A' && c <= 'Z'   ? c - 'A'
            : c >= 'a' && c <= 'z' ? c - 'a' + 26
            : c >= '0' && c <= '9' ? c - '0' + 52
            : c == '+'             ? 62
            : c == '/'             ? 63
                                   : -1;
    if (v < 0)
      continue;
    acc = (acc << 6) | v;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      s[o++] = char(acc >> bits);
    }
  }
  return o;
}

void gemAudio(const uint8_t *b, size_t bytes) {
  if (gemMute || recording || millis() < muteUntil)
    return;
  if (!speaking) {
    speaking = true;
    replyDueAt = 0;
    armed = false;
    faceBase(B_SPEAKING);
    setStatus("SPEAKING");
  }
  gemTurnDone = false;
  for (size_t i = 0; i + 1 < bytes; i += 2) {
    while (gemBuffered() >= GEM_RING - 1)
      delay(5); // buffer full: let playback catch up
    int16_t v = int16_t(b[i] | (b[i + 1] << 8));
    speechPeak = max(speechPeak, abs(int(v)));
    gemRing[gemHead % GEM_RING] = v;
    gemHead = gemHead + 1;
  }
}

void gemSetup() {
  JsonDocument d;
  auto s = d["setup"].to<JsonObject>();
  s["model"] = "models/" GEMINI_MODEL;
  auto g = s["generationConfig"].to<JsonObject>();
  g["responseModalities"].add("AUDIO");
  g["speechConfig"]["voiceConfig"]["prebuiltVoiceConfig"]["voiceName"] = GEMINI_VOICE;
  s["systemInstruction"]["parts"][0]["text"] = GEM_PERSONA;
  auto f = s["tools"][0]["functionDeclarations"].to<JsonArray>();
  auto add = [&](const char *name, const char *desc, const char *prop, const char *const *v, int n) {
    auto t = f.add<JsonObject>();
    t["name"] = name;
    t["description"] = desc;
    t["parameters"]["type"] = "OBJECT";
    t["parameters"]["required"].add(prop);
    auto p = t["parameters"]["properties"][prop].to<JsonObject>();
    p["type"] = "STRING";
    for (int i = 0; i < n; i++)
      p["enum"].add(v[i]);
  };
  add("react", REACT_DESC, "gesture", GESTURE_NAMES, G_COUNT);
  add("look", LOOK_DESC, "direction", LOOK_NAMES, LOOK_COUNT);
  add("switch_ai", SWITCH_DESC, "ai", BRAIN_NAMES, 2);
  addVolumeTool(f, "set_volume", true);
  addNoArgTool(f, "play_game", GAME_DESC, true);
  if (strlen(LINK_NAME)) {
    addLookTool(f, "look_with_camera", true);
    addNoArgTool(f, "take_photo", PHOTO_DESC, true);
  }
  add("treated", TREATED_DESC, "how", TREATED, 2);
  addPlanTools(f, true);
  s["realtimeInputConfig"]["automaticActivityDetection"]["silenceDurationMs"] = 900;
  s["inputAudioTranscription"]["languageCodes"].add("si-LK");
  s["inputAudioTranscription"]["languageCodes"].add("en-US");
  s["outputAudioTranscription"].to<JsonObject>();
  s["contextWindowCompression"]["slidingWindow"].to<JsonObject>();
  auto r = s["sessionResumption"].to<JsonObject>();
  if (gemHandle.length())
    r["handle"] = gemHandle; // keeps the conversation across reconnects
  sendDoc(d);
}

void gemTool(JsonVariant call) {
  JsonDocument d;
  auto out = d["toolResponse"]["functionResponses"].to<JsonArray>();
  for (JsonObject c : call["functionCalls"].as<JsonArray>()) {
    String name = c["name"] | "";
    String result = "ok";
    if (name == "react") {
      Gesture g;
      const char *v = c["args"]["gesture"] | "";
      Serial.printf("TOOL react %s\n", v);
      if (gestureFromName(v, g))
        moodReact(g, SRC_MCP);
      else
        result = "unknown gesture";
      if (temper.sulking)
        result += ". " + moodText();
    } else if (name == "look") {
      const char *v = c["args"]["direction"] | "";
      LookDir dir = lookFromName(v);
      Serial.printf("TOOL look %s\n", v);
      if (dir != LOOK_BAD)
        faceLook(dir);
      else
        result = "unknown direction";
    } else if (name == "switch_ai")
      result = switchByVoice(c["args"]["ai"] | "");
    else if (name == "treated")
      result = moodTool(c["args"]["how"] | "");
    else if (name == "look_with_camera") {
      result = lookTool(c["args"]["question"] | "");
      Serial.printf("TOOL look_with_camera -> %s\n", result.c_str());
    } else if (name == "take_photo")
      result = photoTool();
    else if (name == "play_game")
      result = gameInvite();
    else if (name == "set_volume")
      result = setVolume(c["args"]);
    else if (isPlanTool(name.c_str())) {
      result = planTool(name, c["args"]);
      Serial.printf("TOOL %s -> %s\n", name.c_str(), result.c_str());
    } else
      result = "unknown tool";
    auto o = out.add<JsonObject>();
    o["id"] = c["id"];
    o["name"] = name;
    o["response"]["result"] = result;
  }
  sendDoc(d);
}

void gemMessage(char *s, size_t len) {
  // Take the audio out of the JSON first, so the parser only sees small text.
  static const char KEY[] = "\"data\":";
  char *from = s;
  while (char *k = (char *)memmem(from, s + len - from, KEY, sizeof(KEY) - 1)) {
    char *a = (char *)memchr(k + 7, '"', s + len - k - 7);
    char *b = a ? (char *)memchr(a + 1, '"', s + len - a - 1) : nullptr;
    if (!b)
      break;
    size_t bytes = b64Decode(a + 1, b - a - 1);
    // Copy out through an aligned-safe byte reader.
    gemAudio((const uint8_t *)a + 1, bytes);
    memmove(a + 1, b, s + len - b);
    len -= b - a - 1;
    from = a + 2;
  }
  JsonDocument d;
  auto err = deserializeJson(d, (const char *)s, len);
  if (err) {
    Serial.printf("GEMINI bad JSON (%s, %u bytes)\n", err.c_str(), (unsigned)len);
    return;
  }
  if (!d["setupComplete"].isNull()) {
    ready = true;
    wsFailures = 0;
    gemMute = false;
    gemTurnDone = true;
    Serial.printf("GEMINI ready: %s, voice %s%s\n", GEMINI_MODEL, GEMINI_VOICE,
                  gemHandle.length() ? " (conversation resumed)" : "");
    setStatus(idleText());
  }
  if (!d["sessionResumptionUpdate"].isNull() && (d["sessionResumptionUpdate"]["resumable"] | false))
    gemHandle = d["sessionResumptionUpdate"]["newHandle"] | "";
  if (!d["goAway"].isNull())
    Serial.println("GEMINI goAway: session will be renewed");
  if (!d["toolCall"].isNull())
    gemTool(d["toolCall"]);

  JsonVariant va = d["voiceActivity"];
  String act = va["type"] | "";
  if (act == "ACTIVITY_START") {
    gemHeard = true;
    gemMute = false;
    chatHeardAt = millis();
  } else if (act == "ACTIVITY_END") {
    chatHeardAt = replyDueAt = millis();
    if (recording) { // server decided the person finished
      recording = autoTurn = serialTalk = false;
      faceBase(B_THINKING);
      setStatus("THINKING");
    }
  }
  JsonVariant c = d["serverContent"];
  if (c.isNull())
    return;
  const char *in = c["inputTranscription"]["text"] | "";
  static String heard; // this turn's words, which arrive in pieces
  if (*in) {
    Serial.printf("USER: %s\n", in);
    heard += in;
    noteUserText(heard.c_str());
  }
  gemSaid += c["outputTranscription"]["text"] | "";
  if (c["interrupted"] | false) {
    Serial.println("GEMINI interrupted");
    gemClear();
    gemMute = false;
    gemTurnDone = true;
  }
  if (c["turnComplete"] | false) {
    heard = "";
    if (gemSaid.length())
      Serial.printf("MOCHI: %s\n", gemSaid.c_str());
    gemSaid = "";
    gemMute = false;
    gemTurnDone = true;
  }
}

void eventGemini(WStype_t type, uint8_t *data, size_t len) {
  lastEvent = millis();
  switch (type) {
  case WStype_DISCONNECTED:
    if (wsConnectedAt || ready)
      Serial.println("GEMINI disconnected");
    if (!ready) {
      wsFailures++;
      gemHandle = ""; // an expired handle must not block new sessions
    }
    gemClear();
    ready = recording = speaking = armed = false;
    gemPartLen = 0;
    wsConnectedAt = 0;
    faceBase(B_IDLE);
    setStatus("RECONNECTING");
    return;
  case WStype_CONNECTED:
    Serial.println("GEMINI connected, sending setup");
    wsConnectedAt = millis();
    gemSetup();
    return;
  case WStype_TEXT:
  case WStype_BIN:
    gemMessage((char *)data, len);
    return;
  case WStype_FRAGMENT_TEXT_START:
  case WStype_FRAGMENT_BIN_START:
    gemPartLen = 0; // fall through
  case WStype_FRAGMENT:
  case WStype_FRAGMENT_FIN:
    if (!gemPart)
      gemPart = (uint8_t *)ps_malloc(GEM_MSG_MAX);
    if (!gemPart || gemPartLen + len > GEM_MSG_MAX)
      return;
    memcpy(gemPart + gemPartLen, data, len);
    gemPartLen += len;
    if (type == WStype_FRAGMENT_FIN) {
      gemMessage((char *)gemPart, gemPartLen);
      gemPartLen = 0;
    }
    return;
  default:
    return;
  }
}

// One 60 ms microphone frame as base64 PCM.
void gemSendAudio(const int16_t *p, int samples) {
  static const char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  static char msg[FRAME_SAMPLES * 2 * 4 / 3 + 128];
  const uint8_t *b = (const uint8_t *)p;
  int n = samples * 2, o = sprintf(msg, "%s", "{\"realtimeInput\":{\"audio\":{\"mimeType\":\"audio/pcm;rate=16000\",\"data\":\"");
  for (int i = 0; i + 2 < n; i += 3) { // 1920 bytes divide evenly by 3
    uint32_t v = b[i] << 16 | b[i + 1] << 8 | b[i + 2];
    msg[o++] = T[v >> 18];
    msg[o++] = T[v >> 12 & 63];
    msg[o++] = T[v >> 6 & 63];
    msg[o++] = T[v & 63];
  }
  o += sprintf(msg + o, "\"}}}");
  ws.sendTXT((uint8_t *)msg, o);
}

bool gemBegin() { // buffers and playback task, once
  gemRing = (int16_t *)ps_malloc(GEM_RING * sizeof(int16_t));
  return gemRing &&
         xTaskCreatePinnedToCore(gemPlayTask, "gemplay", 4096, nullptr, 3, nullptr, 0) == pdPASS;
}

void startGemini() {
  static const String h = String("x-goog-api-key: ") + GEMINI_API_KEY;
  ws.beginSslWithCA(GEM_HOST, 443, GEM_PATH, roots, "");
  ws.setExtraHeaders(h.c_str());
  ws.onEvent(eventGemini);
  ws.setReconnectInterval(3000);
  ws.enableHeartbeat(25000, 8000, 2);
  wsFailures = 0;
  wsConnectedAt = 0;
  gemLastUse = millis();
  setStatus("CONNECTING");
}

// Ends the speaking state once the buffered reply has been played.
void gemLoop() {
  if (!speaking)
    return;
  if (gemBuffered())
    lastEvent = millis();
  else if (gemTurnDone)
    endSpeaking();
}
