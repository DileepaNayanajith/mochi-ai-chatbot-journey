// MOCHI S3: Gemini Live / XiaoZhi WebSocket voice client with OLED eyes and pan/tilt head.
// Protocol reference: https://github.com/78/xiaozhi-esp32/tree/main/docs
// (ota.md, websocket.md, mcp-protocol.md). This is an independent Arduino
// client, not the upstream ESP-IDF image.
#include <Arduino.h>
#include <driver/gpio.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <WebSocketsClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <mbedtls/platform.h>
#include <opus.h>
#include "audio.h"
#include "face.h"
#include "pins.h"
#include "roots.h"
#include "plans.h"
#include <vector>
#include "wakeword.h"
#if __has_include("secrets.h")
#include "secrets.h"
#else
#include "secrets.example.h"
#endif

#define FW_VERSION "1.2.0"
#include "settings.h"
#define OTA_URL "https://api.tenclass.net/xiaozhi/ota/"
#define MIC_RATE 16000
#define FRAME_SAMPLES 960   // 60 ms at 16 kHz
#define MAX_TALK_MS 15000
#define HELLO_TIMEOUT_MS 10000

SET_LOOP_TASK_STACK_SIZE(49152);

WebSocketsClient ws;
String uuid, mac, headers, sid, actChallenge;
OpusEncoder *enc = nullptr;
OpusDecoder *dec = nullptr;
int32_t raw[FRAME_SAMPLES];
int16_t pcm[2880], stereo[5760];
uint8_t packet[1500];
bool serialTalk = false, autoTurn = false, wakeOk = false;
// Continuous chat (tap once): MOCHI listens again after every reply.
#define CHAT_IDLE_MS 30000 // end the chat when nobody speaks for this long
bool chat = false;
uint32_t chatHeardAt = 0;  // last speech heard or reply finished
uint32_t chatResumeAt = 0; // earliest time to listen again after a reply
uint32_t replyDueAt = 0;   // speech was sent, reply not started yet
uint32_t muteUntil = 0;    // drop late replies after a chat was ended
// Saying "bye" in a chat: MOCHI answers, then the chat ends and the mic stays off.
bool byeAsked = false, byeReplied = false;
uint32_t byeAt = 0;
#define BYE_WAIT_MS 8000 // end anyway if no goodbye reply starts by then

static bool hasWord(const String &t, const char *w) {
  int n = strlen(w);
  for (int i = t.indexOf(w); i >= 0; i = t.indexOf(w, i + 1)) {
    bool before = i == 0 || !isalpha((unsigned char)t[i - 1]);
    bool after = i + n >= (int)t.length() || !isalpha((unsigned char)t[i + n]);
    if (before && after)
      return true;
  }
  return false;
}

// English and common Sinhala goodbyes, as the speech-to-text writes them.
bool saysBye(const char *text) {
  String t = text;
  t.toLowerCase();
  static const char *latin[] = {"bye", "bye-bye", "byebye", "goodbye", "good bye", "good night",
                                "see you", "ba bye", "bai", "gihin ennam"};
  for (const char *w : latin)
    if (hasWord(t, w))
      return true;
  static const char *sinhala[] = {"බායි", "බායිබායි", "බාය්", "ගිහින් එන්නම්", "සුබ රාත"};
  for (const char *w : sinhala)
    if (t.indexOf(w) >= 0)
      return true;
  return false;
}

// Called with what the person said (XiaoZhi stt, Gemini input transcription).
void moodWords(const char *text);
void noteUserText(const char *text) {
  moodWords(text);
  if (!chat || byeAsked || !saysBye(text))
    return;
  byeAsked = true;
  byeReplied = false;
  byeAt = millis();
  Serial.println("CHAT bye heard: ending after the goodbye");
}
#define AUTO_TURN_MS 9000 // wake-word turn: give up if the server hears nothing
bool audioOk = false, ready = false, recording = false, speaking = false, armed = false;
uint32_t lastEvent = 0, talkStart = 0, wsConnectedAt = 0;
int spkRate = 24000, wsFailures = 0;

enum NetState { NET_OFF, NET_WIFI, NET_OTA, NET_ACTIVATE, NET_WS };
NetState net = NET_OFF;
uint32_t netRetryAt = 0, otaBackoff = 10000;
int actAttempts = 0;

#ifndef MOCHI_WAKE_WORD
#define MOCHI_WAKE_WORD 0
#endif
uint32_t wakePendingAt = 0; // wake word or button while the server was reconnecting

#if MOCHI_WAKE_WORD
// WakeNet runs in its own task, so it keeps hearing "Jarvis" while the main
// loop is blocked by a Wi-Fi/TLS reconnect. The loop owns the mic when
// wakeRun is false.
volatile bool wakeRun = false, wakeBusy = false, wakeHit = false, wakeTest = false;
volatile float wakeGain = 4.0f; // extra gain for WakeNet only

void danceFeed(const int32_t *in, int n);
void wakeTask(void *) {
  static int32_t in[512];
  static int16_t out[512];
  float dc = 0;
  uint32_t lastHit = 0, meterAt = 0;
  int peak = 0, hits = 0;
  for (;;) {
    wakeBusy = wakeRun;
    if (!wakeBusy) {
      vTaskDelay(pdMS_TO_TICKS(5));
      continue;
    }
    size_t n = 0;
    micRead(in, sizeof(in), &n, 100);
    int samples = n / 4;
    danceFeed(in, samples);
    for (int i = 0; i < samples; i++) {
      float x = in[i] / 8192.0f;
      dc += (x - dc) * 0.002f; // remove the microphone's DC offset
      int v = int((x - dc) * wakeGain);
      out[i] = constrain(v, -32768, 32767);
      peak = max(peak, abs(v));
    }
    if (samples && wakeFeed(out, samples) && millis() - lastHit > 1000) {
      lastHit = millis();
      if (wakeTest)
        Serial.printf("WAKETEST hit %d\n", ++hits);
      else
        wakeHit = true;
    }
    if (millis() - meterAt > 1000) {
      if (wakeTest)
        Serial.printf("WAKETEST peak=%d\n", peak);
      else
        hits = 0;
      peak = 0;
      meterAt = millis();
    }
  }
}

// Stops the wake task's mic use before the main loop reads the mic.
void wakePause() {
  wakeRun = false;
  for (int i = 0; i < 40 && wakeBusy; i++)
    delay(5);
  wakeHit = false;
}
#else
void wakePause() {}
#endif

void setStatus(const char *s) {
  faceStatus(s);
  Serial.printf("STATUS %s\n", s);
}

// ---------------------------------------------------------------- audio
// Speech volume in percent (100 = as sent by XiaoZhi). Peaks above ~75% of
// full scale are rounded off instead of clipping harshly.
int speakerVolume = 120;
int speechPeak = 0; // loudest decoded sample of the current reply

inline int16_t speakerSample(int16_t in) {
  const float knee = 24000, room = 8000;
  float x = in * speakerVolume / 100.0f, a = fabsf(x);
  if (a > knee) {
    a = knee + room * (a - knee) / (a - knee + room);
    x = x < 0 ? -a : a;
  }
  return int16_t(x);
}

#include "sfx.h"

// Voice volume control: people say 0-100 (100 = loudest = 300 %, 40 = the old default).
static const char VOLUME_DESC[] =
    "Set Mochi's speaker volume on a 0-100 scale (100 is the loudest). Use 'volume' when the user "
    "says a number, like 'set volume 80'. Use 'change' for 'louder' (+15) or 'quieter' (-15). "
    "Call with neither to read the current level. Returns the new level; confirm it in a few words.";
int volumeLevel() { return (speakerVolume + 1) / 3; }

void saveVolume() {
  Preferences p;
  p.begin("mochi", false);
  p.putInt("volume", speakerVolume);
  p.end();
}

String setVolume(JsonVariant a) {
  int lvl = volumeLevel();
  if (!a["volume"].isNull())
    lvl = a["volume"].as<int>();
  else if (!a["change"].isNull())
    lvl += a["change"].as<int>();
  else
    return "volume is " + String(lvl) + " of 100";
  lvl = constrain(lvl, 5, 100);
  speakerVolume = lvl * 3;
  saveVolume();
  Serial.printf("VOLUME %d of 100 (%d%%)\n", lvl, speakerVolume);
  return "volume set to " + String(lvl) + " of 100";
}

void addVolumeTool(JsonArray tools, const char *name, bool forGemini) {
  auto t = tools.add<JsonObject>();
  t["name"] = name;
  t["description"] = VOLUME_DESC;
  auto s = t[forGemini ? "parameters" : "inputSchema"].to<JsonObject>();
  s["type"] = forGemini ? "OBJECT" : "object";
  auto pr = s["properties"].to<JsonObject>();
  pr["volume"]["type"] = forGemini ? "INTEGER" : "integer";
  pr["volume"]["description"] = "New level, 0-100";
  pr["change"]["type"] = forGemini ? "INTEGER" : "integer";
  pr["change"]["description"] = "Amount to add or take away, like 15 or -15";
}

void playTone(int hz, int ms, int amp) {
  sfxStop();
  const int chunk = 240;
  int16_t buf[chunk * 2];
  int total = spkRate * ms / 1000;
  float phase = 0, inc = 2 * PI * hz / spkRate;
  for (int done = 0; done < total; done += chunk) {
    for (int i = 0; i < chunk; i++) {
      int n = done + i;
      float env = min(1.0f, min(n, total - n) / (spkRate * 0.01f)); // 10 ms fade
      int16_t v = n < total ? int16_t(sinf(phase) * amp * max(0.0f, env)) : 0;
      buf[2 * i] = buf[2 * i + 1] = v;
      phase += inc;
    }
    spkWrite(buf, sizeof(buf), 200);
  }
}

void startupChime() {
  playTone(880, 110, 8000);
  playTone(1320, 140, 8000);
  spkClear();
  Serial.println("SPEAKER test tone played (880 Hz + 1320 Hz)");
}

// Reads `ms` of microphone audio and prints DC, RMS and peak levels.
void micTest(int ms, bool verbose) {
  wakePause();
  size_t n;
  for (int i = 0; i < 4; i++) // discard start-up frames
    micRead(raw, sizeof(raw), &n, 100);
  int frames = max(1, ms / 60);
  double meanSum = 0, varSum = 0;
  int peakAll = 0, zeroFrames = 0, good = 0;
  for (int f = 0; f < frames; f++) {
    n = 0;
    micRead(raw, sizeof(raw), &n, 200);
    int samples = n / 4;
    bool allZero = true;
    double sum = 0, sq = 0;
    for (int i = 0; i < samples; i++) {
      int v = raw[i] >> 13;
      allZero &= raw[i] == 0;
      sum += v;
      sq += double(v) * v;
    }
    if (!samples || allZero) {
      zeroFrames++;
      continue;
    }
    double mean = sum / samples, var = max(0.0, sq / samples - mean * mean);
    int peak = 0;
    for (int i = 0; i < samples; i++)
      peak = max(peak, abs(int((raw[i] >> 13) - mean)));
    if (verbose && f % 4 == 0) {
      int bars = min(40, int(sqrt(var) / 40));
      Serial.printf("MIC rms=%6.0f peak=%6d |", sqrt(var), peak);
      for (int b = 0; b < bars; b++)
        Serial.print('#');
      Serial.println();
    }
    meanSum += mean;
    varSum += var;
    peakAll = max(peakAll, peak);
    good++;
  }
  if (!good) {
    Serial.println("MIC test: SILENT/no data (check BCLK 8, WS 9, SD 11, L/R=GND)");
    return;
  }
  double mean = meanSum / good, rms = sqrt(varSum / good);
  const char *verdict = rms < 2 ? "VERY LOW (check wiring)" : "OK (signal present)";
  Serial.printf("MIC test %d ms: dc=%.0f rms=%.0f peak=%d frames=%d/%d -> %s\n", ms, mean, rms,
                peakAll, good, frames, verdict);
}

// ---------------------------------------------------------------- identity
void identity() {
  mac = WiFi.macAddress();
  mac.toLowerCase();
  Preferences n;
  n.begin("mochi", false);
  uuid = n.getString("id", "");
  if (!uuid.length()) {
    uint8_t b[16];
    esp_fill_random(b, 16);
    b[6] = (b[6] & 15) | 64;
    b[8] = (b[8] & 63) | 128;
    char hex[3];
    for (int i = 0; i < 16; i++) {
      if (i == 4 || i == 6 || i == 8 || i == 10)
        uuid += "-";
      sprintf(hex, "%02x", b[i]);
      uuid += hex;
    }
    n.putString("id", uuid);
  }
  n.end();
}

// POST to the OTA endpoint (activation=false) or its activate path.
// Returns the HTTP status (negative on transport failure).
int otaPost(bool activation, JsonDocument &out) {
  WiFiClientSecure tls;
  tls.setCACert(roots);
  HTTPClient h;
  String url = OTA_URL;
  if (activation)
    url += "activate";
  if (!h.begin(tls, url))
    return -100;
  h.setTimeout(activation ? 15000 : 10000);
  h.setUserAgent("mochi-s3/" FW_VERSION);
  h.addHeader("Device-Id", mac);
  h.addHeader("Client-Id", uuid);
  h.addHeader("Activation-Version", "1");
  h.addHeader("Content-Type", "application/json");
  h.addHeader("Accept-Language", "en-US");
  String body = "{}";
  if (!activation) {
    JsonDocument info;
    info["version"] = 2;
    info["language"] = "en-US";
    info["flash_size"] = ESP.getFlashChipSize();
    info["minimum_free_heap_size"] = String(ESP.getMinFreeHeap());
    info["mac_address"] = mac;
    info["uuid"] = uuid;
    info["chip_model_name"] = "esp32s3";
    info["application"]["name"] = "mochi";
    info["application"]["version"] = FW_VERSION;
    info["application"]["compile_time"] = __DATE__ "T" __TIME__ "Z";
    info["display"]["monochrome"] = true;
    info["display"]["width"] = 128;
    info["display"]["height"] = 64;
    info["board"]["type"] = "mochi-s3";
    info["board"]["name"] = "mochi-s3";
    info["board"]["ssid"] = WiFi.SSID();
    info["board"]["rssi"] = WiFi.RSSI();
    info["board"]["ip"] = WiFi.localIP().toString();
    info["board"]["mac"] = mac;
    info["protocol"]["features"]["mcp"] = true;
    info["protocol"]["features"]["aec"] = false;
    serializeJson(info, body);
  }
  int code = h.POST(body);
  String resp = code > 0 ? h.getString() : String();
  h.end();
  Serial.printf("%s HTTP %d (%u bytes)\n", activation ? "Activate" : "OTA", code, resp.length());
  if (code == 200 && !activation && deserializeJson(out, resp))
    return -200; // invalid JSON
  return code;
}

// ---------------------------------------------------------------- websocket
void sendDoc(JsonDocument &d) {
  String s;
  serializeJson(d, s);
  ws.sendTXT(s);
}

bool gemini = false;       // active brain: Google Gemini, otherwise XiaoZhi
uint32_t switchAt = 0;     // when to change brain (0 = no change requested)
const char *idleText() { return gemini ? "GEMINI READY" : "XIAOZHI READY"; }

static const char SWITCH_DESC[] =
    "Switch Mochi to its other AI. Call only when the user clearly asks to change or switch the "
    "AI to XiaoZhi or Gemini. Say a very short goodbye; the change happens right after.";
static const char *const BRAIN_NAMES[] = {"gemini", "xiaozhi"};

// Voice request: switches once the current reply has finished.
const char *switchByVoice(const char *to) {
  if (!strcmp(to, gemini ? "gemini" : "xiaozhi"))
    return "already using it";
  if (strcmp(to, "gemini") && strcmp(to, "xiaozhi"))
    return "unknown AI";
  switchAt = millis() + 4000;
  return "ok, switching after this reply";
}

uint32_t replyStartAt = 0; // XiaoZhi announced a reply
#include "fun.h"
#include "cam.h"

static const char GAME_DESC[] =
    "Open Mochi's phone page: chess, tic-tac-toe, rock-paper-scissors and the live camera. "
    "Call when the person wants to play a game with you or watch the camera on the phone.";
String gameInvite();
extern bool wifiTest;

void addNoArgTool(JsonArray tools, const char *name, const char *desc, bool forGemini) {
  auto t = tools.add<JsonObject>();
  t["name"] = name;
  t["description"] = desc;
  if (!forGemini) {
    t["inputSchema"]["type"] = "object";
    t["inputSchema"]["properties"].to<JsonObject>();
  }
}

static const char REACT_DESC[] =
    "Physically express Mochi's feeling with OLED eyes and a smooth head movement. "
    "Call it once, before or while replying, whenever the conversation has emotional "
    "meaning. Choose from the meaning of the whole conversation, not single words: "
    "happy or excited for good news and achievements, sad for bad news or when the "
    "user is hurting (show sympathy), angry only for playful indignation, surprised "
    "for unexpected news, curious for interesting questions, confused when unclear, "
    "thinking while reasoning, love for affection or thanks, sleepy when tired or "
    "saying good night, nod when you agree or say yes, shake when you disagree or say "
    "no, neutral otherwise. Stronger feelings, which also make a noise: laughing for something "
    "really funny, crying for something heartbreaking, disgusted for something gross, sulky when "
    "offended. burp, sneeze, hiccup and yawn are jokes: use them when asked, or rarely for fun.";
// XiaoZhi sends the feeling of every reply by itself (llm emotion events). A tool
// call makes its server think twice, so it is only for what the events cannot do.
static const char REACT_DESC_XZ[] =
    "Act out a feeling or a funny noise. Call it only when the user asks Mochi to act, pretend, nod, shake "
    "its head, burp, sneeze, hiccup or yawn, or says something gross (disgusted). Never call it for ordinary "
    "talk: Mochi already shows the feeling of each reply by itself.";
static const char LOOK_DESC[] =
    "Turn Mochi's head in a direction when the user asks it to look somewhere. "
    "Movement is bounded. The head keeps looking there until another look (use center to return) or gesture, or 60 seconds.";

void addLookTool(JsonArray tools, const char *name, bool forGemini) {
  auto t = tools.add<JsonObject>();
  t["name"] = name;
  t["description"] = LOOKAT_DESC;
  if (forGemini)
    t["behavior"] = "BLOCKING"; // wait for the picture instead of guessing meanwhile
  auto s = t[forGemini ? "parameters" : "inputSchema"].to<JsonObject>();
  s["type"] = forGemini ? "OBJECT" : "object";
  s["required"].to<JsonArray>().add("question");
  s["properties"]["question"]["type"] = forGemini ? "STRING" : "string";
  s["properties"]["question"]["description"] = "What to find out from the picture";
}

void addTool(JsonArray tools, const char *name, const char *desc, const char *prop,
             const char *const *values, int count) {
  auto t = tools.add<JsonObject>();
  t["name"] = name;
  t["description"] = desc;
  auto s = t["inputSchema"].to<JsonObject>();
  s["type"] = "object";
  s["required"].to<JsonArray>().add(prop);
  auto g = s["properties"][prop].to<JsonObject>();
  g["type"] = "string";
  for (int i = 0; i < count; i++)
    g["enum"].add(values[i]);
}

// Device-side MCP server (legacy 2024-11-05 flow). Unknown methods, including
// server/discover from dual-version gateways, get -32601 so they fall back.
void mcp(JsonVariant p) {
  if (p["id"].isNull())
    return; // notification
  JsonDocument d;
  d["type"] = "mcp";
  d["session_id"] = sid;
  auto q = d["payload"].to<JsonObject>();
  q["jsonrpc"] = "2.0";
  q["id"] = p["id"];
  String method = p["method"] | "";
  String tool = p["params"]["name"] | "";
  Serial.printf("MCP <- %s %s\n", method.c_str(), tool.c_str());
  auto r = q["result"].to<JsonObject>();
  auto reply = [&](const char *text, bool err) {
    auto a = r["content"].to<JsonArray>().add<JsonObject>();
    a["type"] = "text";
    a["text"] = text;
    r["isError"] = err;
  };
  if (method == "initialize") {
    JsonVariant v = p["params"]["capabilities"]["vision"];
    visionUrl = v["url"] | "";
    visionToken = v["token"] | "";
    Serial.printf("VISION service: %s\n", visionUrl.length() ? visionUrl.substring(0, visionUrl.indexOf('/', 8)).c_str() : "none");
    r["protocolVersion"] = "2024-11-05";
    r["capabilities"]["tools"].to<JsonObject>();
    r["serverInfo"]["name"] = "mochi";
    r["serverInfo"]["version"] = FW_VERSION;
  } else if (method == "tools/list") {
    auto tools = r["tools"].to<JsonArray>();
    const char *gestures[G_COUNT];
    for (int i = 0; i < G_COUNT; i++)
      gestures[i] = GESTURE_NAMES[i];
    addTool(tools, "self.robot.react",
            REACT_DESC_XZ,
            "gesture", gestures, G_COUNT);
    const char *dirs[LOOK_COUNT];
    for (int i = 0; i < LOOK_COUNT; i++)
      dirs[i] = LOOK_NAMES[i];
    addTool(tools, "self.robot.look",
            LOOK_DESC,
            "direction", dirs, LOOK_COUNT);
    addTool(tools, "self.robot.switch_ai", SWITCH_DESC, "ai", BRAIN_NAMES, 2);
    addVolumeTool(tools, "self.audio_speaker.set_volume", false);
    addNoArgTool(tools, "self.robot.play_game", GAME_DESC, false);
    if (strlen(LINK_NAME)) {
      addLookTool(tools, "self.camera.take_photo", false);
      addNoArgTool(tools, "self.camera.show_photo", PHOTO_DESC, false);
    }
    addPlanTools(tools, false);
  } else if (method == "tools/call" && tool == "self.robot.react") {
    Gesture g;
    const char *v = p["params"]["arguments"]["gesture"] | "";
    if (gestureFromName(v, g)) {
      moodReact(g, SRC_MCP);
      reply(temper.sulking ? ("true. " + moodText()).c_str() : "true", false);
    } else
      reply("unknown gesture", true);
  } else if (method == "tools/call" && tool == "self.robot.look") {
    LookDir dir = lookFromName(p["params"]["arguments"]["direction"] | "");
    if (dir != LOOK_BAD) {
      faceLook(dir);
      reply("true", false);
    } else
      reply("unknown direction", true);
  } else if (method == "tools/call" && tool == "self.robot.switch_ai") {
    reply(switchByVoice(p["params"]["arguments"]["ai"] | ""), false);
  } else if (method == "tools/call" && tool == "self.camera.take_photo") {
    String out = lookTool(p["params"]["arguments"]["question"] | "");
    Serial.printf("TOOL take_photo -> %s\n", out.c_str());
    reply(out.c_str(), out.startsWith("error"));
  } else if (method == "tools/call" && tool == "self.camera.show_photo") {
    String out = photoTool();
    reply(out.c_str(), out.startsWith("error"));
  } else if (method == "tools/call" && tool == "self.robot.play_game") {
    reply(gameInvite().c_str(), false);
  } else if (method == "tools/call" && tool == "self.audio_speaker.set_volume") {
    reply(setVolume(p["params"]["arguments"]).c_str(), false);
  } else if (method == "tools/call" && tool.startsWith("self.planner.")) {
    String out = planTool(tool.substring(13), p["params"]["arguments"]);
    Serial.printf("TOOL %s -> %s\n", tool.c_str(), out.c_str());
    reply(out.c_str(), out.startsWith("error"));
  } else {
    q.remove("result");
    q["error"]["code"] = -32601;
    q["error"]["message"] = "Method not found";
  }
  sendDoc(d);
}

void endSpeaking() {
  speaking = replySound = false;
  chatHeardAt = millis();
  chatResumeAt = millis() + 500; // let the speaker ring out first
  faceBase(B_IDLE);
  setStatus(chat ? "CHAT" : idleText());
}

void abortSpeaking();

#include "gemini.h"

#define REPLY_WAIT_MS 45000 // wait this long for its voice
uint32_t tracePingAt = 0;
bool trace = false; // serial 'trace': print every XiaoZhi message

void eventWS(WStype_t type, uint8_t *data, size_t len) {
  lastEvent = millis();
  static int audioFrames = 0;
  if (trace && type == WStype_PONG)
    Serial.printf("TRACE pong after %u ms\n", unsigned(millis() - tracePingAt));
  if (type == WStype_BIN)
    audioFrames++;
  else if (trace && type == WStype_TEXT) {
    Serial.printf("TRACE %d audio, then %.*s\n", audioFrames, (int)min<size_t>(len, 400), (const char *)data);
    audioFrames = 0;
  }
  switch (type) {
  case WStype_DISCONNECTED:
    if (wsConnectedAt || ready)
      Serial.println("WS disconnected");
    if (!ready)
      wsFailures++;
    ready = recording = speaking = armed = false;
    wsConnectedAt = 0;
    faceBase(B_IDLE);
    setStatus("RECONNECTING");
    return;
  case WStype_CONNECTED:
    Serial.println("WS connected, sending hello");
    wsConnectedAt = millis();
    ws.sendTXT(R"({"type":"hello","version":1,"features":{"mcp":true},"transport":"websocket",)"
               R"("audio_params":{"format":"opus","sample_rate":16000,"channels":1,"frame_duration":60}})");
    return;
  case WStype_BIN: {
    if (!ready || !dec || recording || millis() < muteUntil)
      return;
    int n = opus_decode(dec, data, len, pcm, 2880, 0);
    if (n <= 0)
      return;
    for (int i = 0; i < n; i++) {
      speechPeak = max(speechPeak, abs(int(pcm[i])));
      stereo[2 * i] = stereo[2 * i + 1] = speakerSample(pcm[i]);
    }
    if (!replySound) { // the voice starts now
      replySound = true;
      faceBase(B_SPEAKING);
      setStatus("SPEAKING");
    }
    sfxWait(); // a noise at the start of the reply finishes first
    spkWrite(stereo, n * 4, 200);
    return;
  }
  case WStype_TEXT:
    break;
  default:
    return;
  }
  if (len > 16384)
    return;
  JsonDocument d;
  if (deserializeJson(d, data, len))
    return;
  String t = d["type"] | "";
  if (t == "hello") {
    int rate = d["audio_params"]["sample_rate"] | 24000;
    if (rate != 24000 && rate != 16000) {
      setStatus("RATE ERROR");
      return;
    }
    if (dec)
      opus_decoder_destroy(dec);
    int err;
    dec = opus_decoder_create(rate, 1, &err);
    sid = d["session_id"] | "";
    sfxStop();
    if (rate != spkRate && spkSetRate(rate))
      spkRate = rate;
    ready = dec && spkRate == rate;
    Serial.printf("Server hello: session=%s downlink=%d Hz\n", sid.c_str(), rate);
    if (ready)
      wsFailures = 0;
    setStatus(ready ? idleText() : "HELLO ERROR");
  } else if (t == "llm") {
    const char *emo = d["emotion"] | "";
    Gesture g;
    if (*emo) {
      bool known = gestureFromName(emo, g);
      Serial.printf("EMOTION %s%s\n", emo, known ? "" : " (unmapped -> neutral)");
      moodReact(g, SRC_EMOTION);
    }
  } else if (t == "stt") {
    Serial.printf("USER: %s\n", (const char *)(d["text"] | ""));
    if (millis() < muteUntil)
      return;
    noteUserText(d["text"] | "");
    chatHeardAt = replyDueAt = millis();
    if (autoTurn && recording) { // server VAD finished the wake-word turn
      recording = autoTurn = false;
      setStatus("THINKING");
    }
    faceBase(B_THINKING);
  } else if (t == "mcp") {
    replyStartAt = millis(); // still working on the reply
    mcp(d["payload"]);
  } else if (t == "tts") {
    String st = d["state"] | "";
    if (st == "start") {
      if (millis() < muteUntil) { // chat already ended by the user
        abortSpeaking();
        return;
      }
      replyDueAt = 0;
      speaking = true;
      replySound = false;
      replyStartAt = millis();
      recording = armed = false;
      faceBase(B_THINKING); // XiaoZhi can take many seconds before the voice starts
      setStatus("THINKING");
    } else if (st == "sentence_start") {
      if (chat && !speaking && millis() >= muteUntil) { // a very late reply: stop listening, play it
        speaking = true;
        replySound = recording = autoTurn = false;
        replyStartAt = millis();
        replyDueAt = 0;
      }
      Serial.printf("MOCHI: %s\n", (const char *)(d["text"] | ""));
    } else if (st == "stop") {
      spkClear();
      endSpeaking();
    }
  } else if (t == "alert") {
    Serial.printf("ALERT %s: %s\n", (const char *)(d["status"] | ""),
                  (const char *)(d["message"] | ""));
  }
}

// Reads the OTA response and starts the WebSocket. Returns false on error.
bool startWebSocket(JsonDocument &d) {
  String url = d["websocket"]["url"] | "";
  if (!url.startsWith("wss://") || (d["websocket"]["version"] | 1) != 1) {
    Serial.printf("OTA response has no usable websocket (mqtt=%d websocket=%d)\n",
                  !d["mqtt"].isNull(), !d["websocket"].isNull());
    setStatus("NEED WSS V1");
    return false;
  }
  int slash = url.indexOf('/', 6);
  if (slash < 7)
    return false;
  String host = url.substring(6, slash), path = url.substring(slash),
         token = d["websocket"]["token"] | "";
  int port = 443, colon = host.indexOf(':');
  if (colon > 0) {
    port = host.substring(colon + 1).toInt();
    host.remove(colon);
  }
  Serial.printf("WebSocket %s:%d%s (token %s)\n", host.c_str(), port, path.c_str(),
                token.length() ? "present" : "none");
  headers = "Device-Id: " + mac + "\r\nClient-Id: " + uuid + "\r\nProtocol-Version: 1";
  if (token.length()) {
    headers += "\r\nAuthorization: ";
    if (token.indexOf(' ') == -1)
      headers += "Bearer ";
    headers += token;
  }
  ws.beginSslWithCA(host.c_str(), port, path.c_str(), roots, "");
  ws.setExtraHeaders(headers.c_str());
  ws.onEvent(eventWS);
  ws.setReconnectInterval(4000);
  ws.enableHeartbeat(25000, 8000, 2);
  wsFailures = 0;
  wsConnectedAt = 0;
  setStatus("CONNECTING");
  return true;
}

void otaStep() {
  if (gemini) {
    startGemini();
    net = NET_WS;
    return;
  }
  JsonDocument d;
  setStatus("CHECKING XIAOZHI");
  int code = otaPost(false, d);
  if (code != 200) {
    setStatus("OTA ERROR");
    netRetryAt = millis() + otaBackoff;
    Serial.printf("OTA retry in %u s\n", (unsigned)(otaBackoff / 1000));
    otaBackoff = min<uint32_t>(otaBackoff * 2, 300000);
    return;
  }
  otaBackoff = 10000;
  Serial.printf("OTA keys: websocket=%d mqtt=%d activation=%d firmware=%d server_time=%d\n",
                !d["websocket"].isNull(), !d["mqtt"].isNull(), !d["activation"].isNull(),
                !d["firmware"].isNull(), !d["server_time"].isNull());
  if (!d["activation"].isNull()) {
    String c = d["activation"]["code"] | "?";
    actChallenge = d["activation"]["challenge"] | "";
    Serial.printf("ACTIVATION CODE: %s  (add the device at https://xiaozhi.me)\n", c.c_str());
    String msg = d["activation"]["message"] | "";
    if (msg.length())
      Serial.printf("Activation message: %s\n", msg.c_str());
    faceCode(c.c_str());
    setStatus("ENTER CODE ON XIAOZHI.ME");
    net = NET_ACTIVATE;
    actAttempts = 0;
    netRetryAt = millis() + 3000;
    return;
  }
  faceCode("");
  if (startWebSocket(d))
    net = NET_WS;
  else
    netRetryAt = millis() + 60000;
}

void activateStep() {
  JsonDocument d;
  int code = otaPost(true, d);
  actAttempts++;
  if (code == 200) {
    Serial.println("Activation complete");
    faceCode("");
    net = NET_OTA;
    netRetryAt = millis();
    return;
  }
  if (actAttempts >= 10) { // re-query OTA, as upstream firmware does
    net = NET_OTA;
    netRetryAt = millis() + 1000;
    return;
  }
  netRetryAt = millis() + (code == 202 ? 3000 : 10000);
}

// ---------------------------------------------------------------- button
// Non-blocking debounce: the level must stay stable for BUTTON_DEBOUNCE_MS
// before it is accepted. Active LOW (pressed = 0 with INPUT_PULLUP).
struct Button {
  bool stable = false, lastRaw = false;
  uint32_t changedAt = 0, fakeAt = 0; // fakeAt: serial 'tap', works without the real button
  bool pressedEdge = false, releasedEdge = false;
  void update() {
    pressedEdge = releasedEdge = false;
    uint32_t now = millis();
    bool raw = digitalRead(PIN_BUTTON) == LOW;
    if (fakeAt && now - fakeAt < 10000)
      raw = now - fakeAt > 200 && now - fakeAt < 350;
    if (raw != lastRaw) {
      lastRaw = raw;
      changedAt = now;
    } else if (raw != stable && now - changedAt >= BUTTON_DEBOUNCE_MS) {
      stable = raw;
      (stable ? pressedEdge : releasedEdge) = true;
    }
  }
};
Button button;

// Counts quick taps in an interrupt, so none are missed while the main loop
// is busy with audio or the network. Three within 1.5 s switch the brain.
volatile uint32_t tapAt[3] = {0, 0, 0}, tapEdgeAt = 0;
volatile bool tripleTap = false;
void IRAM_ATTR onButtonEdge() {
  uint32_t now = millis();
  bool settled = now - tapEdgeAt > BUTTON_DEBOUNCE_MS;
  tapEdgeAt = now;
  if (!settled || digitalRead(PIN_BUTTON) != LOW)
    return;
  tapAt[0] = tapAt[1];
  tapAt[1] = tapAt[2];
  tapAt[2] = now;
  if (tapAt[0] && now - tapAt[0] < 1500) {
    tripleTap = true;
    tapAt[0] = tapAt[1] = tapAt[2] = 0;
  }
}

// ---------------------------------------------------------------- talk
void listen(bool start, bool autoMode) {
  if (start) {
    sfxStop(); // the microphone must not hear it
    turnRude = turnKind = false;
  }
  JsonDocument d;
  d["type"] = "listen";
  d["session_id"] = sid;
  d["mode"] = autoMode ? "auto" : "manual"; // auto: server VAD ends the turn
  autoTurn = start && autoMode;
  d["state"] = start ? "start" : "stop";
  if (!gemini)
    sendDoc(d);
  else if (!start)
    ws.sendTXT("{\"realtimeInput\":{\"audioStreamEnd\":true}}");
  if (start)
    gemHeard = false;
  gemLastUse = millis();
  recording = start;
  armed = false;
  faceBase(start ? B_LISTENING : B_THINKING);
  setStatus(start ? "LISTENING" : "THINKING");
  if (!start)
    replyDueAt = millis();
  if (start) {
    muteUntil = replyDueAt = 0;
    wakePause();
    talkStart = millis();
    opus_encoder_ctl(enc, OPUS_RESET_STATE);
    size_t n;
    for (int i = 0; i < 8; i++) {
      micRead(raw, sizeof(raw), &n, 0);
      if (!n)
        break;
    }
  }
}

void abortSpeaking() {
  JsonDocument d;
  d["type"] = "abort";
  d["session_id"] = sid;
  d["reason"] = "wake_word_detected";
  if (gemini) { // no cancel message exists: drop the rest of this reply
    gemMute = !gemTurnDone;
    gemClear();
  } else
    sendDoc(d);
  spkClear();
  speaking = replySound = false;
  Serial.println("Barge-in: aborted TTS");
}

void chatStart() {
  Serial.println("CHAT started (tap again or say bye to stop)");
  chat = true;
  byeAsked = false;
  serialTalk = false;
  chatHeardAt = millis();
  wakePause();
  playTone(1320, 70, 8000);
  spkClear();
  listen(true, true);
}

void chatStop(const char *why) {
  Serial.printf("CHAT ended (%s)\n", why);
  chat = false;
  bool bye = byeAsked;
  byeAsked = false;
  if (recording)
    listen(false);
  if (!bye)
    abortSpeaking(); // also cancels a reply that is still being prepared
  recording = autoTurn = false;
  replyDueAt = 0;
  muteUntil = millis() + 4000;
  playTone(880, 90, 8000);
  spkClear();
  faceBase(B_IDLE);
  setStatus(idleText());
}

// ---------------------------------------------------------------- serial
void printStatus() {
  Serial.printf("FW %s | chip %s rev %d | flash %u MB | PSRAM %u KB (free %u KB) | heap free "
                "%u KB (min %u KB)\n",
                FW_VERSION, ESP.getChipModel(), ESP.getChipRevision(),
                (unsigned)(ESP.getFlashChipSize() >> 20), (unsigned)(ESP.getPsramSize() >> 10),
                (unsigned)(ESP.getFreePsram() >> 10), (unsigned)(ESP.getFreeHeap() >> 10),
                (unsigned)(ESP.getMinFreeHeap() >> 10));
  Serial.printf("Button reads %s\n", digitalRead(PIN_BUTTON) == LOW ? "PRESSED" : "released");
  Serial.printf("WiFi %s rssi %d | net state %d | ws ready %d | servos %s\n",
                WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString().c_str() : "down",
                WiFi.RSSI(), int(net), ready, servoArmed ? "armed" : "disarmed");
}

#define BDAY_NOTES 25
bool playBirthday(int notes);

void serialCommand(String v) {
  v.trim();
  if (v == "setup" || v.startsWith("setup ")) // before lower-casing: passwords and keys
    return settingsCommand(v);
  v.toLowerCase();
  if (!v.length())
    return;
  Gesture g;
  if (v == "help") {
    Serial.println("Commands: <gesture> | look left|right|up|down|center | arm | disarm | servotest | chtest | lookdemo | "
                   "rude | kind | scan | mic | tone | talk | send | status | setup | reboot | forget");
    Serial.print("Gestures:");
    for (auto n : GESTURE_NAMES)
      Serial.printf(" %s", n);
    Serial.println();
  } else if (gestureFromName(v.c_str(), g))
    moodReact(g, SRC_LOCAL);
  else if (v == "rude" || v == "kind") { // same as the AI's "treated" tool
    turnRude = turnKind = false;
    Serial.println(moodTool(v == "rude" ? "badly" : "kindly"));
  }
  else if (v.startsWith("look ")) {
    LookDir d = lookFromName(v.substring(5).c_str());
    if (d == LOOK_BAD)
      Serial.println("look left|right|up|down|center|up_left|up_right|down_left|down_right");
    else
      faceLook(d);
  } else if (v == "arm")
    servoArm(true);
  else if (v == "disarm")
    servoArm(false);
  else if (v == "servotest")
    servoTest();
  else if (v == "chtest")
    channelTest();
  else if (v == "lookdemo")
    lookDemo();
  else if (v == "scan")
    scanRequest = true;
  else if (v == "mic")
    micTest(3000, true);
  else if (v.startsWith("volume")) { // "volume" shows it, "volume 150" saves it
    Preferences p;
    p.begin("mochi", false);
    if (v.length() > 7) {
      speakerVolume = constrain(v.substring(7).toInt(), 10, 300);
      p.putInt("volume", speakerVolume);
    }
    p.end();
    Serial.printf("VOLUME %d%% = %d of 100 (last speech peak %d of 32767)\n", speakerVolume,
                  volumeLevel(), speechPeak);
    speechPeak = 0;
  } else if (v == "tone")
    startupChime();
  else if (v == "status")
    printStatus();
  else if (v.startsWith("txpower ")) { // quarter-dBm units, e.g. 34 = 8.5 dBm
    WiFi.setTxPower((wifi_power_t)v.substring(8).toInt());
    Serial.printf("WiFi TX power now %d (quarter dBm)\n", (int)WiFi.getTxPower());
  } else if (v == "nettest") { // DNS -> TCP -> TLS diagnostics for the OTA host
    IPAddress ip;
    bool dns = WiFi.hostByName("api.tenclass.net", ip);
    Serial.printf("NETTEST dns=%d ip=%s\n", dns, ip.toString().c_str());
    WiFiClient tcp;
    uint32_t t0 = millis();
    int r = tcp.connect(ip, 443, 5000);
    Serial.printf("NETTEST tcp443=%d (%u ms) errno=%d\n", r, (unsigned)(millis() - t0), errno);
    tcp.stop();
    WiFiClient g;
    Serial.printf("NETTEST tcp google:80=%d\n", g.connect("www.google.com", 80, 5000));
    g.stop();
    WiFiClient g2;
    Serial.printf("NETTEST tcp 1.1.1.1:443=%d\n", g2.connect(IPAddress(1, 1, 1, 1), 443, 5000));
    g2.stop();
    Serial.printf("NETTEST txpower=%d rssi=%d\n", (int)WiFi.getTxPower(), WiFi.RSSI());
    Serial.printf("NETTEST gw=%s dns=%s mask=%s\n", WiFi.gatewayIP().toString().c_str(),
                  WiFi.dnsIP().toString().c_str(), WiFi.subnetMask().toString().c_str());
    WiFiClientSecure t1;
    t1.setCACert(roots);
    Serial.printf("NETTEST tls(ca)=%d\n", t1.connect("api.tenclass.net", 443, 8000));
    char err[100] = "";
    Serial.printf("NETTEST tls last error %d %s\n", t1.lastError(err, sizeof(err)), err);
    t1.stop();
    WiFiClientSecure t2;
    t2.setInsecure();
    Serial.printf("NETTEST tls(insecure)=%d\n", t2.connect("api.tenclass.net", 443, 8000));
    t2.stop();
  }
  else if (v == "talk" && ready && !recording) {
    serialTalk = true; // speak now; 'send' ends the turn
    listen(true);
  } else if (v == "photo") { // countdown, then the photo on the screen
    Serial.println(photoTool());
  } else if (v == "camera") { // photo at once
    Serial.println(camPhoto() ? "CAMERA ok" : "CAMERA not connected");
  } else if (v == "trace") {
    trace = !trace;
    Serial.printf("TRACE %s\n", trace ? "on" : "off");
  } else if (v.startsWith("ask ") && ready && gemini && !recording) { // typed instead of spoken
    JsonDocument d;
    d["realtimeInput"]["text"] = v.substring(4);
    muteUntil = 0;
    sendDoc(d);
    replyDueAt = millis();
  } else if (v.startsWith("ask ") && ready && !recording) {
    JsonDocument d;
    d["session_id"] = sid;
    d["type"] = "listen";
    d["state"] = "detect";
    d["text"] = v.substring(4);
    muteUntil = 0;
    turnRude = turnKind = false;
    sendDoc(d);
    replyDueAt = millis();
  } else if (v == "song") // test the birthday tune
    playBirthday(BDAY_NOTES), spkClear();
  else if (v.startsWith("get /")) { // asks the phone page's server, to test games without a phone
    xTaskCreate([](void *p) {
      { // the connection must close before the task ends
        WiFiClient c;
        HTTPClient h;
        h.begin(c, "127.0.0.1", 80, (const char *)p);
        int code = h.GET();
        Serial.printf("GET %d %s\n", code, code > 0 ? h.getString().c_str() : h.errorToString(code).c_str());
        h.end();
      }
      free(p);
      vTaskDelete(nullptr);
    }, "get", 6144, strdup(v.c_str() + 4), 1, nullptr);
  } else if (v == "live") { // speed of the phone's live view, asked for the way a phone does
    uint32_t t0 = millis(), bytes = 0;
    int n = 0, bad = 0;
    while (millis() - t0 < 5000) {
      WiFiClient c;
      HTTPClient h;
      h.begin(c, "127.0.0.1", 81, "/live.jpg");
      int code = h.GET();
      if (code != 200)
        Serial.printf("LIVE HTTP %d\n", code);
      if (code == 200) {
        n++;
        bytes += h.getSize();
        uint8_t skip[512];
        while (c.connected() || c.available())
          if (c.read(skip, sizeof(skip)) <= 0)
            delay(1);
      } else
        bad++;
      h.end();
    }
    Serial.printf("LIVE %d pictures in 5 s, %d refused, %u KB\n", n, bad, unsigned(bytes >> 10));
  } else if (v == "offline" || v == "online") {
    wifiTest = v == "offline";
    WiFi.disconnect();
    Serial.println("Home Wi-Fi test switched");
  } else if (v == "game")
    Serial.printf("GAME %s\n", gameInvite().c_str());
  else if (v == "chat" && ready) // same as a short tap
    chat ? chatStop("serial") : chatStart();
  else if (v == "send" && recording) {
    serialTalk = false;
    listen(false);
  }
#if MOCHI_WAKE_WORD
  else if (v.startsWith("wakethr "))
    wakeSetThreshold(v.substring(8).toFloat());
  else if (v.startsWith("wakegain ")) {
    wakeGain = constrain(v.substring(9).toFloat(), 0.5f, 16.0f);
    Serial.printf("WAKE gain %.1f\n", wakeGain);
  } else if (v == "waketest") { // count detections without starting a turn
    wakeTest = !wakeTest;
    Serial.printf("WAKETEST %s\n", wakeTest ? "on" : "off");
  }
#endif
  else if (v == "focus skip") // self-test: jump to the end of this round or break
    focusSkip();
  else if (v.startsWith("tool ")) { // tool start_countdown {"seconds":10}
    int sp = v.indexOf(' ', 5);
    JsonDocument a;
    if (sp > 0)
      deserializeJson(a, v.substring(sp + 1));
    Serial.println(planTool(sp > 0 ? v.substring(5, sp) : v.substring(5), a));
  }
  else if (v == "tap")
    button.fakeAt = millis();
  else if (v.startsWith("taps ")) { // self-test: fake button taps via the pull resistor
    xTaskCreate([](void *n) {
      for (int i = 0; i < (int)(intptr_t)n; i++) {
        gpio_set_pull_mode((gpio_num_t)PIN_BUTTON, GPIO_PULLDOWN_ONLY);
        vTaskDelay(pdMS_TO_TICKS(120));
        gpio_set_pull_mode((gpio_num_t)PIN_BUTTON, GPIO_PULLUP_ONLY);
        vTaskDelay(pdMS_TO_TICKS(200));
      }
      vTaskDelete(nullptr);
    }, "taps", 2560, (void *)(intptr_t)constrain(v.substring(5).toInt(), 1, 5), 4, nullptr);
  }
  else if (v == "brain gemini" || v == "brain xiaozhi") {
    if (gemini == (v == "brain gemini"))
      Serial.printf("Already using %s\n", v.substring(6).c_str());
    else
      switchAt = millis();
  }
  else if (v == "reboot")
    ESP.restart();
  else if (v == "forget") { // new XiaoZhi identity (needs re-binding)
    Preferences n;
    n.begin("mochi", false);
    n.remove("id");
    n.end();
    Serial.println("Client-Id cleared; rebooting");
    delay(200);
    ESP.restart();
  } else
    Serial.printf("Unknown command '%s' (try help)\n", v.c_str());
}

// ---------------------------------------------------------------- main
void setup() {
  Serial.setRxBufferSize(1024); // a whole "setup" line
  Serial.begin(115200);
  Serial.setTimeout(30);
  uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 1500)
    delay(10);
  Serial.printf("\n=== MOCHI S3 %s ===\n", FW_VERSION);
  Serial.printf("Reset reason: %d\n", int(esp_reset_reason()));
  printStatus();
  settingsLoad();
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(PIN_BUTTON), onButtonEdge, CHANGE);
  // Encrypted connections keep their buffers in PSRAM: two at once (the talk and a
  // photo upload) do not fit in the internal memory.
  if (psramFound())
    mbedtls_platform_set_calloc_free(
        [](size_t n, size_t s) -> void * {
          void *p = n * s >= 256 ? heap_caps_calloc(n, s, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) : nullptr;
          return p ? p : heap_caps_calloc(n, s, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        },
        [](void *p) { heap_caps_free(p); });
  initFace();
  setStatus("HARDWARE TEST");
  {
    Preferences p;
    p.begin("mochi", true);
    speakerVolume = p.getInt("volume", speakerVolume);
    p.end();
  }
  plansLoad();
  audioOk = audioBegin(MIC_RATE, spkRate);
  if (!audioOk)
    setStatus("I2S ERROR");
  else {
    sfxBegin();
    startupChime();
    micTest(1000, false);
  }
  int err;
  enc = opus_encoder_create(MIC_RATE, 1, OPUS_APPLICATION_VOIP, &err);
  if (!enc) {
    setStatus("OPUS ERROR");
    return;
  }
  opus_encoder_ctl(enc, OPUS_SET_COMPLEXITY(1));
  opus_encoder_ctl(enc, OPUS_SET_BITRATE(20000));
  Serial.printf("Opus encoder ready, heap free %u KB\n", (unsigned)(ESP.getFreeHeap() >> 10));
#if MOCHI_WAKE_WORD
  wakeOk = wakeBegin();
  if (wakeOk)
    wakeOk = xTaskCreatePinnedToCore(wakeTask, "wake", 8192, nullptr, 2, nullptr, 0) == pdPASS;
  wakeRun = wakeOk;
  Serial.printf("Wake word: %s\n", wakeOk ? "say \"Jarvis\" to talk" : "unavailable (button only)");
#endif
  {
    Preferences p;
    p.begin("mochi", true);
    bool usable = MOCHI_WAKE_WORD && geminiKey.length() > 20 && gemBegin();
    gemini = usable && p.getString("brain", "gemini") == "gemini";
    p.end();
    Serial.printf("Brain: %s\n", gemini ? "Google Gemini (Sinhala + English)" : "XiaoZhi (English)");
  }
  faceReact(G_HAPPY, SRC_LOCAL);
  if (!homeSsid.length()) {
    setStatus("PRINTPRO3D.LK/FLASH");
    return;
  }
  WiFi.mode(strlen(LINK_NAME) ? WIFI_AP_STA : WIFI_STA);
  linkBegin();
  WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t) {
    Serial.println("MOCHI Wi-Fi: a device joined");
  }, ARDUINO_EVENT_WIFI_AP_STACONNECTED);
  WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t) {
    Serial.println("MOCHI Wi-Fi: a device left");
  }, ARDUINO_EVENT_WIFI_AP_STADISCONNECTED);
  WiFi.onEvent([](WiFiEvent_t e, WiFiEventInfo_t info) {
    static uint8_t lastReason = 0;
    uint8_t r = info.wifi_sta_disconnected.reason;
    if (r != lastReason) // avoid flooding while retrying
      Serial.printf("WiFi disconnected, reason %u\n", r);
    lastReason = r;
  }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  {
    int found = WiFi.scanNetworks();
    int match = -1;
    for (int i = 0; i < found; i++)
      if (WiFi.SSID(i) == homeSsid)
        match = i;
    if (match >= 0)
      Serial.printf("WiFi scan: %d networks, configured SSID visible (rssi %d, ch %d)\n", found,
                    WiFi.RSSI(match), WiFi.channel(match));
    else
      Serial.printf("WiFi scan: %d networks, configured SSID NOT visible (2.4 GHz only)\n",
                    found);
    WiFi.scanDelete();
  }
  WiFi.setAutoReconnect(!strlen(LINK_NAME)); // with MOCHI's own Wi-Fi on, homeWifiLoop() does it
  WiFi.setSleep(false);
  WiFi.begin(homeSsid.c_str(), homePass.c_str());
  // Full 20 dBm makes this board's small antenna drop most TCP packets on the
  // ESP-IDF 6 build (measured with 'nettest'); 15 dBm is reliable.
  WiFi.setTxPower(WIFI_POWER_15dBm);
  identity();
  Serial.printf("Device-Id %s\n", mac.c_str());
  configTime(0, 0, "pool.ntp.org", "time.google.com");
  net = NET_WIFI;
  setStatus("WIFI / CLOCK");
}

// ---------------------------------------------------------------- alerts
struct Alert {
  bool active = false, spoken = false;
  Plan plan;
  int rings = 0;
  uint32_t nextAt = 0, startedAt = 0;
  String say; // focus timer: what the AI should tell the person
} alertNow;

void alertEnd(const char *why) {
  Serial.printf("ALERT done (%s)\n", why);
  alertNow.active = false;
  faceAlert("", "");
  faceBase(B_IDLE);
}

// Lets Gemini say the alert, in the language it was saved in. XiaoZhi does not
// accept text to speak, so there the alert is chimes and the screen only.
void alertSpeak() {
  const Plan &p = alertNow.plan;
  String what = p.type == PLAN_BIRTHDAY ? String("Today is the birthday of \"") + p.text + "\". Announce it happily and suggest wishing them."
                : p.type == PLAN_TIMER  ? String("The countdown") + (p.text[0] ? String(" for \"") + p.text + "\"" : String("")) + " has finished. Tell the person."
                                        : String("It is time for this reminder: \"") + p.text + "\". Remind the person now.";
  if (alertNow.say.length())
    what = alertNow.say;
  what = "[Mochi event] " + what + " One short warm sentence, " + String(alertNow.say.length() ? "in the language the person speaks" : "in the language of the quoted text") + ". Do not set anything new.";
  JsonDocument d;
  d["realtimeInput"]["text"] = what;
  muteUntil = 0;
  gemMute = false;
  sendDoc(d);
  replyDueAt = millis();
  alertNow.spoken = true;
}

#include "game.h"

void alertStart(const char *title, const char *text, const String &say) {
  alertNow = Alert();
  alertNow.active = true;
  alertNow.plan.type = PLAN_TIMER;
  alertNow.say = say;
  alertNow.startedAt = alertNow.nextAt = millis();
  Serial.printf("ALERT %s\n", title);
  faceWake();
  faceAlert(title, text);
  gemLastUse = millis(); // reconnect if asleep
}

#include "dance.h"

// Happy Birthday (traditional), 3/4 time: {Hz, sixteenths}. 0 Hz = rest.
static const int16_t BDAY_SONG[][2] = {
    {392, 3}, {392, 1}, {440, 4}, {392, 4}, {523, 4}, {494, 8},             // happy birthday to you
    {392, 3}, {392, 1}, {440, 4}, {392, 4}, {587, 4}, {523, 8},             // happy birthday to you
    {392, 3}, {392, 1}, {784, 4}, {659, 4}, {523, 4}, {494, 4}, {440, 8},   // happy birthday dear ...
    {698, 3}, {698, 1}, {659, 4}, {523, 4}, {587, 4}, {523, 10}};           // happy birthday to you
#define BDAY_SIXTEENTH_MS 100
#define BDAY_LINE1 6
static_assert(sizeof(BDAY_SONG) / sizeof(BDAY_SONG[0]) == BDAY_NOTES, "song length"); // notes in the first line, used for the reminder rings after the first

// Plays the tune note by note; a button press stops it. Returns false if stopped.
bool playBirthday(int notes) {
  for (int i = 0; i < notes; i++) {
    int ms = BDAY_SONG[i][1] * BDAY_SIXTEENTH_MS;
    playTone(BDAY_SONG[i][0] ? BDAY_SONG[i][0] : 1000, ms - 25, BDAY_SONG[i][0] ? 9000 : 0);
    playTone(1000, 25, 0); // short gap so repeated notes are heard as two
    button.update();
    if (button.pressedEdge) {
      spkClear();
      return false;
    }
  }
  return true;
}

// Returns true while the button press belongs to the alert.
bool alertLoop() {
  uint32_t now = utcNow();
  if (!alertNow.active) {
    static uint32_t checkedAt = 0;
    if (!now || millis() - checkedAt < 250)
      return false;
    checkedAt = millis();
    for (auto &p : plans) {
      Plan before = p;
      bool due = takeDue(p, now);
      if (!due && before.type == p.type && before.due == p.due)
        continue;
      plansSave();
      if (!due)
        continue;
      alertNow = Alert();
      alertNow.active = true;
      alertNow.plan = before;
      alertNow.startedAt = alertNow.nextAt = millis();
      Serial.printf("ALERT %s\n", planLine(before, now).c_str());
      const char *title = before.type == PLAN_TIMER ? "TIME IS UP" : before.type == PLAN_BIRTHDAY ? "BIRTHDAY" : "REMINDER";
      faceWake();
      faceAlert(title, before.text);
      gemLastUse = millis(); // reconnect if asleep
      break;
    }
    return false;
  }
  if (button.pressedEdge) {
    if (speaking)
      abortSpeaking();
    alertEnd("button");
    return true;
  }
  bool timer = alertNow.plan.type == PLAN_TIMER;
  uint32_t age = millis() - alertNow.startedAt;
  // Never talk over a conversation; a silent open chat may be interrupted.
  if (speaking || replyDueAt)
    return false;
  if (recording) {
    if (alertNow.spoken || alertNow.rings) {
      alertEnd("conversation");
      return false;
    }
    if (!chat || millis() - chatHeardAt < 4000)
      return false;
    if (gemini)
      ws.sendTXT("{\"realtimeInput\":{\"audioStreamEnd\":true}}");
    recording = autoTurn = false;
  }
  if (alertNow.spoken && (chat || timer || alertNow.rings >= 3)) {
    alertEnd("announced");
    return false;
  }
  if (gemini && !alertNow.spoken && ready && alertNow.rings >= (timer ? 2 : 1)) {
    alertSpeak();
    alertNow.nextAt = millis() + 20000;
    return false;
  }
  if (int32_t(millis() - alertNow.nextAt) < 0)
    return false;
  if (alertNow.rings >= (timer && !alertNow.say.length() ? 12 : 5) || age > 180000) {
    alertEnd("no answer");
    return false;
  }
  alertNow.rings++;
  wakePause();
  faceReact(alertNow.plan.type == PLAN_BIRTHDAY ? G_LOVE : G_EXCITED, SRC_LOCAL);
  if (alertNow.plan.type == PLAN_BIRTHDAY) { // the whole song first, then its first line
    int n = alertNow.rings == 1 ? BDAY_NOTES : BDAY_LINE1;
    if (!playBirthday(n)) {
      alertEnd("button");
      return true;
    }
  } else {
    static const int TIMER_N[] = {1568, 0, 1568, 0, 1568, 0}, REM_N[] = {784, 988, 1175, 1568};
    const int *notes = timer ? TIMER_N : REM_N;
    for (int i = 0; i < (timer ? 6 : 4); i++)
      playTone(notes[i] ? notes[i] : 1000, timer ? 90 : 160, notes[i] ? 9000 : 0);
  }
  spkClear();
  alertNow.nextAt = millis() + (timer ? 1500 : alertNow.spoken || !gemini ? 15000 : 6000);
  return false;
}

// Changes between Gemini and XiaoZhi without a restart; the choice is saved.
void switchBrain() {
  switchAt = 0;
  if (tripleTap) { // the third tap is handled here, not in loop()
    tripleTap = false;
    if (moodPoke()) {
      button.stable = button.lastRaw = digitalRead(PIN_BUTTON) == LOW;
      return;
    }
  }
  if (!gemini && !gemRing) {
    Serial.println("Cannot switch: no Gemini key saved (see setup)");
    setStatus("NO GEMINI KEY");
    playTone(300, 200, 8000);
    return;
  }
  chat = false;
  if (speaking || recording)
    chatStop("switching AI");
  ws.disconnect();
  ready = recording = speaking = autoTurn = serialTalk = false;
  replyDueAt = muteUntil = wakePendingAt = 0;
  gemMute = false;
  gemini = !gemini;
  Preferences p;
  p.begin("mochi", false);
  p.putString("brain", gemini ? "gemini" : "xiaozhi");
  p.end();
  Serial.printf("Brain switched to %s\n", gemini ? "Gemini" : "XiaoZhi");
  setStatus(gemini ? "GEMINI" : "XIAOZHI");
  playTone(gemini ? 880 : 1320, 90, 8000); // rising = Gemini, falling = XiaoZhi
  playTone(gemini ? 1320 : 880, 130, 8000);
  spkClear();
  faceReact(G_HAPPY, SRC_LOCAL);
  if (net == NET_WS || net == NET_ACTIVATE)
    net = NET_OTA;
  otaBackoff = 10000;
  netRetryAt = millis();
  // The last of the three taps must not start a turn.
  button.stable = button.lastRaw = digitalRead(PIN_BUTTON) == LOW;
}

// Looking for the home Wi-Fi interrupts MOCHI's own, so without it MOCHI looks often for
// half a minute and then only every 20 seconds. Phone games and the camera go on.
bool wifiTest = false; // serial 'offline': pretend the home Wi-Fi is gone
void homeWifiLoop() {
  static uint32_t lostAt = 0, triedAt = 0;
  if (!strlen(LINK_NAME) || net == NET_OFF)
    return;
  if (WiFi.status() == WL_CONNECTED) {
    lostAt = 0;
    return;
  }
  if (!lostAt)
    lostAt = triedAt = millis() | 1;
  if (int32_t(millis() - triedAt) < (int32_t(millis() - lostAt) < 30000 ? 4000 : 20000))
    return;
  triedAt = millis();
  WiFi.disconnect();
  WiFi.begin(wifiTest ? "mochi-offline-test" : homeSsid.c_str(), homePass.c_str());
}

// Without the wake word nothing else reads the microphone between turns.
void danceMic() {
#if MOCHI_WAKE_WORD
  if (wakeOk)
    return;
#endif
  if (!danceHear || recording)
    return;
  size_t n = 0;
  micRead(raw, sizeof(raw), &n, 100);
  danceFeed(raw, n / 4);
}

void loop() {
  if (Serial.available())
    serialCommand(Serial.readStringUntil('\n'));
  gameLoop();
  homeWifiLoop();

  // Debounced button edges are logged for hardware verification.
  button.update();
  bool held = button.stable;
  if (button.pressedEdge) {
    Serial.println("BUTTON pressed");
    faceWake();
  }
  if (button.releasedEdge)
    Serial.println("BUTTON released");
  if (tripleTap || (switchAt && int32_t(millis() - switchAt) >= 0 && !speaking)) {
    switchBrain();
    return;
  }

  focusLoop();
  if (alertLoop())
    return;
  if (danceLoop(button.pressedEdge, recording || speaking || chat || replyDueAt || alertNow.active || sfxBusy))
    return;
  danceMic();
  moodLoop();
  camLoop();
  if (button.pressedEdge && moodPoke())
    return;
  funnyLoop(recording || speaking || chat || replyDueAt || held || alertNow.active || gameTouched || danceOn || countdownEnd > utcNow());

#if MOCHI_WAKE_WORD
  if (!ready) { // no Wi-Fi / XiaoZhi yet: react now, listen once connected
    wakeRun = wakeOk;
    if (wakeHit) {
      wakeHit = false;
      wakePendingAt = millis();
      Serial.println("WAKE WORD detected, XiaoZhi not connected; will listen when ready");
      faceReact(G_SURPRISED, SRC_LOCAL);
    }
  }
#endif

  if (net == NET_OFF || !enc) {
    delay(10);
    return;
  }
  if (WiFi.status() == WL_CONNECTED && time(nullptr) < 1700000000) {
    // Wi-Fi is up but the clock (needed for TLS) is not: retry SNTP.
    static uint32_t ntpKick = 0;
    if (!ntpKick)
      ntpKick = millis();
    if (millis() - ntpKick > 15000) {
      ntpKick = millis();
      Serial.println("Clock not synced yet; retrying NTP");
      configTime(0, 0, "time.google.com", "pool.ntp.org", "time.cloudflare.com");
    }
  }
  if (WiFi.status() != WL_CONNECTED || time(nullptr) < 1700000000) {
    if (net != NET_WIFI) {
      ws.disconnect();
      ready = recording = speaking = armed = false;
      net = NET_WIFI;
      faceBase(B_IDLE);
      setStatus("WIFI LOST");
    }
    delay(10);
    return;
  }
  if (net == NET_WIFI) {
    Serial.printf("WiFi up %s, clock synced\n", WiFi.localIP().toString().c_str());
    net = NET_OTA;
    netRetryAt = millis();
  }
  if (net == NET_OTA || net == NET_ACTIVATE) {
    if (int32_t(millis() - netRetryAt) >= 0)
      net == NET_OTA ? otaStep() : activateStep();
    delay(10);
    return;
  }

  // NET_WS
  if (gemini && !ready) {
    if (button.pressedEdge || (wakePendingAt && millis() - wakePendingAt < 1000)) {
      if (button.pressedEdge)
        wakePendingAt = millis(); // listen as soon as we are connected
      gemLastUse = millis();
    }
    if (!wsConnectedAt && millis() - gemLastUse > GEM_SLEEP_MS) {
      static uint32_t noted = 0;
      if (noted != gemLastUse) {
        noted = gemLastUse;
        Serial.println("GEMINI sleeping: say Jarvis or press the button to reconnect");
        setStatus("SLEEPING");
      }
      delay(10);
      return;
    }
  }
  ws.loop();
  if (trace && ready && millis() - tracePingAt > 3000) { // is a slow reply the link or the server?
    tracePingAt = millis();
    ws.sendPing();
  }
  if (gemini)
    gemLoop();
  if (wsConnectedAt && !ready && millis() - wsConnectedAt > HELLO_TIMEOUT_MS) {
    Serial.println("No server hello in time; reconnecting");
    wsConnectedAt = 0;
    wsFailures++;
    ws.disconnect();
  }
  if (wsFailures >= 4) { // token/URL may be stale: ask OTA again
    Serial.println("Repeated WebSocket failures; refreshing OTA config");
    ws.disconnect();
    wsFailures = 0;
    net = NET_OTA;
    netRetryAt = millis() + (gemini ? 30000 : 5000);
    return;
  }
  if (speaking && (gemini || replySound ? millis() - lastEvent > 15000 : millis() - replyStartAt > REPLY_WAIT_MS))
    endSpeaking();
  if (replyDueAt && !chat && !speaking && !recording && millis() - replyDueAt > 12000) {
    replyDueAt = 0; // nothing was heard or no answer came
    Serial.println("No reply; back to idle");
    faceBase(B_IDLE);
    setStatus(idleText());
  }
  if (!ready) {
    delay(2);
    return;
  }
  // Button turn logic (one press edge = one action, 300 ms guard):
  //  - press and HOLD (>= 600 ms): talk while held, release to send
  //  - short TAP (< 600 ms): continuous chat; tap again to stop it
  //  - 15 s limit; pressing while MOCHI speaks interrupts it
  static uint32_t turnEndedAt = 0;
  if (!held)
    armed = true;
  bool press = button.pressedEdge && armed && millis() - turnEndedAt > 300;
  if (chat) {
    if (press) {
      chatStop("button");
      turnEndedAt = millis();
      return;
    }
    if (recording && millis() - chatHeardAt > CHAT_IDLE_MS) {
      chatStop("no speech");
      turnEndedAt = millis();
      return;
    }
    if (byeAsked) { // let MOCHI say goodbye, then close the chat
      if (speaking)
        byeReplied = true;
      else if (byeReplied || millis() - byeAt > BYE_WAIT_MS) {
        chatStop("bye");
        turnEndedAt = millis();
        return;
      } else if (!recording) {
        delay(2);
        return;
      }
    }
    bool waiting = replyDueAt && millis() - replyDueAt < 15000;
    if (!recording && !speaking) {
      if (!waiting && !sfxBusy && sfxNext == SND_NONE && int32_t(millis() - chatResumeAt) >= 0)
        listen(true, true);
      delay(2);
      return;
    }
  }
  if (speaking) {
    if (press) { // barge-in
      abortSpeaking();
      listen(true);
    }
    delay(2);
    return;
  }
  if (!recording && press) {
    listen(true);
    press = false;
  }
  if (recording && button.releasedEdge && !autoTurn && !serialTalk) {
    uint32_t heldMs = millis() - talkStart;
    if (heldMs < 600) {
      Serial.printf("Short tap (%u ms)\n", (unsigned)heldMs);
      chatStart();
      return;
    }
  }
  bool endTurn = false;
  if (recording && !chat) { // in a chat the server ends each turn
    if (millis() - talkStart > MAX_TALK_MS) {
      Serial.println("15 s limit reached; sending");
      endTurn = true;
    } else if (autoTurn) {
      endTurn = press || millis() - talkStart > AUTO_TURN_MS;
      if (endTurn)
        Serial.println("Wake turn ended (button or timeout)");
    } else if (serialTalk)
      endTurn = false;
    else
      endTurn = button.releasedEdge;
  }
  if (endTurn) {
    Serial.printf("Turn sent after %u ms\n", (unsigned)(millis() - talkStart));
    serialTalk = autoTurn = false;
    listen(false);
    turnEndedAt = millis();
  }
#if MOCHI_WAKE_WORD
  // Idle: the wake task listens for "Jarvis".
  if (wakeOk && !recording && !speaking) {
    wakeRun = true;
    bool pending = wakePendingAt && millis() - wakePendingAt < 8000;
    wakePendingAt = 0;
    if ((wakeHit && !sfxBusy && millis() - turnEndedAt > 1000) || pending) {
      Serial.printf("WAKE WORD detected: %s\n", wnWord);
      wakePause();
      playTone(1320, 70, 8000); // short "I'm here" blip
      spkClear();
      serialTalk = false;
      listen(true, true);
      faceReact(G_SURPRISED, SRC_LOCAL); // eyes pop open, head lifts
    } else {
      wakeHit = false;
      delay(2);
    }
    return;
  }
  wakeRun = false;
#endif
  if (recording) {
    size_t n = 0;
    micRead(raw, sizeof(raw), &n, 100);
    if (n == sizeof(raw)) {
      for (int i = 0; i < FRAME_SAMPLES; i++)
        pcm[i] = constrain(raw[i] >> 13, -32768, 32767);
      if (gemini)
        gemSendAudio(pcm, FRAME_SAMPLES);
      else {
        int bytes = opus_encode(enc, pcm, FRAME_SAMPLES, packet, sizeof(packet));
        if (bytes > 0)
          ws.sendBIN(packet, bytes);
      }
    }
  } else
    delay(2);
}
