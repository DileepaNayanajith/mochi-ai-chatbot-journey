#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <WebSocketsClient.h>
#include <ArduinoJson.h>
#include <driver/i2s.h>
#include <opus.h>
#include "face.h"
#include "roots.h"
#if __has_include("secrets.h")
#include "secrets.h"
#else
#include "secrets.example.h"
#endif
SET_LOOP_TASK_STACK_SIZE(49152);
WebSocketsClient ws;
String uuid, mac, headers, sid;
bool online = false, ready = false, recording = false, speaking = false,
     armed = false;
unsigned long lastEvent, started;
OpusEncoder *enc;
OpusDecoder *dec;
int32_t raw[960];
int16_t pcm[2880], stereo[5760];
uint8_t packet[1500];
bool audioBus(bool input) {
  auto p = input ? I2S_NUM_0 : I2S_NUM_1;
  i2s_config_t c = {};
  c.mode = i2s_mode_t(I2S_MODE_MASTER | (input ? I2S_MODE_RX : I2S_MODE_TX));
  c.sample_rate = input ? 16000 : 24000;
  c.bits_per_sample =
      input ? I2S_BITS_PER_SAMPLE_32BIT : I2S_BITS_PER_SAMPLE_16BIT;
  c.channel_format =
      input ? I2S_CHANNEL_FMT_ONLY_LEFT : I2S_CHANNEL_FMT_RIGHT_LEFT;
  c.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  c.dma_buf_count = 6;
  c.dma_buf_len = 240;
  c.tx_desc_auto_clear = true;
  i2s_pin_config_t pins = {};
  pins.mck_io_num = -1;
  pins.bck_io_num = input ? 8 : 12;
  pins.ws_io_num = input ? 9 : 13;
  pins.data_in_num = input ? 11 : -1;
  pins.data_out_num = input ? -1 : 14;
  return i2s_driver_install(p, &c, 0, nullptr) == ESP_OK &&
         i2s_set_pin(p, &pins) == ESP_OK;
}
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
bool post(bool activation, JsonDocument &out) {
  WiFiClientSecure tls;
  tls.setCACert(roots);
  HTTPClient h;
  String url = "https://api.tenclass.net/xiaozhi/ota/";
  if (activation)
    url += "activate";
  if (!h.begin(tls, url))
    return false;
  h.setUserAgent("mochi-s3/1.0.0");
  h.addHeader("Device-Id", mac);
  h.addHeader("Client-Id", uuid);
  h.addHeader("Activation-Version", "1");
  h.addHeader("Content-Type", "application/json");
  h.addHeader("Accept-Language", "en-US");
  JsonDocument info;
  String body = "{}";
  if (!activation) {
    info["version"] = 2;
    info["mac_address"] = mac;
    info["chip_model_name"] = "esp32s3";
    info["flash_size"] = ESP.getFlashChipSize();
    info["application"]["name"] = "mochi";
    info["application"]["version"] = "1.0.0";
    info["board"]["type"] = "mochi-s3";
    info["board"]["mac"] = mac;
    serializeJson(info, body);
  }
  int code = h.POST(body);
  Serial.printf("Bootstrap HTTP %d\n", code);
  bool ok = code == 200 && (activation || !deserializeJson(out, h.getString()));
  h.end();
  return ok;
}
void sendDoc(JsonDocument &d) {
  String s;
  serializeJson(d, s);
  ws.sendTXT(s);
}
void mcp(JsonVariant p) {
  if (p["id"].isNull())
    return;
  JsonDocument d;
  d["type"] = "mcp";
  d["session_id"] = sid;
  auto q = d["payload"].to<JsonObject>();
  q["id"] = p["id"];
  q["jsonrpc"] = "2.0";
  String method = p["method"] | "";
  auto r = q["result"].to<JsonObject>();
  if (method == "initialize") {
    r["protocolVersion"] = "2024-11-05";
    r["capabilities"]["tools"].to<JsonObject>();
    r["serverInfo"]["name"] = "mochi";
    r["serverInfo"]["version"] = "1.0";
  } else if (method == "tools/list") {
    auto t = r["tools"].to<JsonArray>().add<JsonObject>();
    t["name"] = "self.robot.react";
    t["description"] = "Choose a brief face and head gesture matching the "
                       "user's meaning before replying.";
    auto s = t["inputSchema"].to<JsonObject>();
    s["type"] = "object";
    s["required"].to<JsonArray>().add("gesture");
    auto g = s["properties"]["gesture"].to<JsonObject>();
    g["type"] = "string";
    for (auto v :
         {"happy", "sad", "surprised", "curious", "nod", "shake", "neutral"})
      g["enum"].add(v);
  } else if (method == "tools/call" &&
             p["params"]["name"] == "self.robot.react") {
    const char *v = p["params"]["arguments"]["gesture"] | "neutral";
    react(v);
    auto a = r["content"].to<JsonArray>().add<JsonObject>();
    a["type"] = "text";
    a["text"] = "OK";
  } else {
    q.remove("result");
    q["error"]["code"] = -32601;
    q["error"]["message"] = "Unsupported method";
  }
  sendDoc(d);
}
void eventWS(WStype_t type, uint8_t *data, size_t len) {
  lastEvent = millis();
  if (type == WStype_DISCONNECTED) {
    ready = recording = speaking = armed = false;
    status = "RECONNECT";
    return;
  }
  if (type == WStype_CONNECTED) {
    ws.sendTXT(
        R"({"type":"hello","version":1,"features":{"mcp":true},"transport":"websocket","audio_params":{"format":"opus","sample_rate":16000,"channels":1,"frame_duration":60}})");
    return;
  }
  if (type == WStype_BIN && ready && dec && !recording) {
    int n = opus_decode(dec, data, len, pcm, 2880, 0);
    if (n <= 0)
      return;
    for (int i = 0; i < n; i++)
      stereo[2 * i] = stereo[2 * i + 1] = pcm[i] / 3;
    size_t sent;
    i2s_write(I2S_NUM_1, stereo, n * 4, &sent, pdMS_TO_TICKS(200));
    return;
  }
  if (type != WStype_TEXT || len > 16384)
    return;
  JsonDocument d;
  if (deserializeJson(d, data, len))
    return;
  String t = d["type"] | "";
  if (t == "hello") {
    int rate = d["audio_params"]["sample_rate"] | 24000;
    if (rate != 24000 && rate != 16000) {
      status = "RATE ERROR";
      return;
    }
    if (dec)
      opus_decoder_destroy(dec);
    int err;
    dec = opus_decoder_create(rate, 1, &err);
    sid = d["session_id"] | "";
    ready =
        dec && sid.length() && i2s_set_sample_rates(I2S_NUM_1, rate) == ESP_OK;
    status = ready ? "HOLD TO TALK" : "HELLO ERROR";
  } else if (t == "llm" && d["emotion"].is<const char *>())
    react(d["emotion"]);
  else if (t == "mcp")
    mcp(d["payload"]);
  else if (t == "tts") {
    if (d["state"] == "start") {
      speaking = true;
      recording = false;
      armed = false;
      status = "SPEAKING";
    }
    if (d["state"] == "stop") {
      speaking = false;
      status = "HOLD TO TALK";
    }
  }
}
bool connectAI() {
  JsonDocument d;
  if (!post(false, d)) {
    status = "OTA ERROR";
    return false;
  }
  if (!d["activation"].isNull()) {
    status = String("Pair ") + (d["activation"]["code"] | "?");
    Serial.println(status);
    tick();
    delay(200);
    for (int i = 0; i < 30; i++) {
      delay(3000);
      if (post(true, d))
        break;
    }
    return false;
  }
  String url = d["websocket"]["url"] | "";
  if (!url.startsWith("wss://") || (d["websocket"]["version"] | 1) != 1) {
    status = "NEED WSS V1";
    return false;
  }
  int slash = url.indexOf('/', 6);
  if (slash < 7)
    return false;
  String host = url.substring(6, slash), path = url.substring(slash),
         token = d["websocket"]["token"] | "";
  int colon = host.indexOf(':');
  int port = 443;
  if (colon > 0) {
    port = host.substring(colon + 1).toInt();
    host.remove(colon);
  }
  headers = "Device-Id: " + mac + "\r\nClient-Id: " + uuid +
            "\r\nProtocol-Version: 1";
  if (token.length()) {
    headers += "\r\nAuthorization: ";
    if (token.indexOf(' ') == -1)
      headers += "Bearer ";
    headers += token;
  }
  ws.beginSslWithCA(host.c_str(), port, path.c_str(), roots, "");
  ws.setExtraHeaders(headers.c_str());
  ws.onEvent(eventWS);
  ws.setReconnectInterval(5000);
  status = "CONNECTING";
  return true;
}
void listen(bool start) {
  JsonDocument d;
  d["type"] = "listen";
  d["session_id"] = sid;
  d["mode"] = "manual";
  d["state"] = start ? "start" : "stop";
  sendDoc(d);
  recording = start;
  armed = false;
  status = start ? "LISTENING" : "THINKING";
  if (start) {
    started = millis();
    opus_encoder_ctl(enc, OPUS_RESET_STATE);
    size_t n;
    for (int i = 0; i < 8; i++) {
      i2s_read(I2S_NUM_0, raw, sizeof(raw), &n, 0);
      if (!n)
        break;
    }
  }
}
void setup() {
  Serial.begin(115200);
  delay(900);
  pinMode(10, INPUT_PULLDOWN);
  initFace();
  tick();
  if (!strlen(WIFI_NAME)) {
    status = "SERIAL DEMO";
    return;
  }
  if (!audioBus(true) || !audioBus(false)) {
    status = "I2S ERROR";
    return;
  }
  int err;
  enc = opus_encoder_create(16000, 1, OPUS_APPLICATION_VOIP, &err);
  if (!enc) {
    status = "OPUS ERROR";
    return;
  }
  opus_encoder_ctl(enc, OPUS_SET_COMPLEXITY(1));
  opus_encoder_ctl(enc, OPUS_SET_BITRATE(20000));
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_NAME, WIFI_PASS);
  identity();
  configTime(0, 0, "pool.ntp.org", "time.google.com");
  status = "WIFI / CLOCK";
}
void loop() {
  tick();
  if (Serial.available()) {
    String v = Serial.readStringUntil('\n');
    v.trim();
    if (v.length())
      react(v.c_str());
  }
  if (online && WiFi.status() != WL_CONNECTED) {
    ws.disconnect();
    recording = ready = speaking = online = armed = false;
    status = "WIFI LOST";
  }
  if (!enc || WiFi.status() != WL_CONNECTED || time(nullptr) < 1700000000) {
    delay(5);
    return;
  }
  if (!online) {
    static uint32_t retry = 0;
    if (int32_t(millis() - retry) >= 0) {
      online = connectAI();
      retry = millis() + 15000;
    }
    delay(5);
    return;
  }
  ws.loop();
  if (speaking && millis() - lastEvent > 15000) {
    speaking = false;
    status = "HOLD TO TALK";
  }
  if (!ready || speaking) {
    delay(2);
    return;
  }
  bool held = digitalRead(10);
  if (!held)
    armed = true;
  if (!recording && held && armed)
    listen(true);
  if (recording && (!held || millis() - started > 15000))
    listen(false);
  if (recording) {
    size_t n = 0;
    i2s_read(I2S_NUM_0, raw, sizeof(raw), &n, pdMS_TO_TICKS(100));
    if (n == sizeof(raw)) {
      for (int i = 0; i < 960; i++)
        pcm[i] = constrain(raw[i] >> 13, -32768, 32767);
      int bytes = opus_encode(enc, pcm, 960, packet, sizeof(packet));
      if (bytes > 0)
        ws.sendBIN(packet, bytes);
    }
  } else
    delay(2);
}
