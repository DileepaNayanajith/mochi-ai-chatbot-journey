#pragma once
// MOCHI's eye: the ESP32-CAM (../MochiCam) joins a Wi-Fi that MOCHI makes itself, so
// photos need no computer and no home network. The AI needs internet to look at one.
// Included by main.cpp after fun.h.
#include <mbedtls/base64.h>
#if __has_include("link.h")
#include "link.h"
#else
#include "link.example.h"
#endif
#define CAM_HOST "192.168.4.10" // fixed in MochiCam
#define CAM_MAX (160 * 1024)
#define PHOTO_SHOW_MS 9000

String visionUrl, visionToken; // where XiaoZhi's server looks at photos (sent at connect)
uint8_t *camJpeg = nullptr;    // in PSRAM
size_t camLen = 0;
int photoCount = 0;            // countdown for "take my photo", 0 = off
uint32_t photoNextAt = 0;

void linkBegin() {
  if (!strlen(LINK_NAME))
    return;
  bool ok = WiFi.softAP(LINK_NAME, LINK_PASS, 1, 0, 4);
  Serial.printf("CAMERA LINK Wi-Fi \"%s\" %s\n", LINK_NAME, ok ? "on" : "failed");
}

volatile uint32_t camSeenAt = 0; // last answer from the camera
SemaphoreHandle_t camLock = xSemaphoreCreateRecursiveMutex(); // one request at a time

// GET from the camera board into buf; returns the number of bytes, 0 on failure.
size_t camGet(const char *path, uint8_t *buf, size_t max, int timeoutMs) {
  xSemaphoreTakeRecursive(camLock, portMAX_DELAY);
  WiFiClient c;
  HTTPClient h;
  h.setConnectTimeout(2500);
  h.setTimeout(timeoutMs);
  if (!h.begin(c, CAM_HOST, 80, path)) {
    xSemaphoreGiveRecursive(camLock);
    return 0;
  }
  int code = h.GET(), size = h.getSize();
  size_t got = 0;
  if (code == 200 && size > 0 && size_t(size) <= max) {
    uint32_t t0 = millis();
    while (got < size_t(size) && millis() - t0 < uint32_t(timeoutMs)) {
      int n = c.read(buf + got, size - got);
      if (n > 0)
        got += n;
      else
        delay(2);
    }
    if (got != size_t(size))
      got = 0;
  }
  h.end();
  xSemaphoreGiveRecursive(camLock);
  if (got)
    camSeenAt = millis();
  else if (code != 404) // 404: older camera firmware without this address
    Serial.printf("CAMERA %s failed (HTTP %d)\n", path, code);
  return got;
}

// Is the camera there? Asks it when it has not answered for a while.
bool camLinked() {
  uint8_t b[96];
  return WiFi.softAPgetStationNum() && ((camSeenAt && millis() - camSeenAt < 5000) || camGet("/status", b, sizeof(b), 1000));
}

// Takes a photo and shows it on the screen.
bool camPhoto() {
  static uint8_t bits[1024];
  uint32_t t0 = millis();
  if (!camJpeg)
    camJpeg = (uint8_t *)ps_malloc(CAM_MAX);
  xSemaphoreTakeRecursive(camLock, portMAX_DELAY); // photo and screen picture must match
  camLen = 0;
  for (int i = 0; i < 2 && !camLen && camJpeg && WiFi.softAPgetStationNum(); i++)
    camLen = camGet("/photo", camJpeg, CAM_MAX, 5000);
  bool screen = camLen && camGet("/screen", bits, sizeof(bits), 2000) == sizeof(bits);
  xSemaphoreGiveRecursive(camLock);
  if (!camLen)
    return false;
  if (screen)
    facePhoto(bits, PHOTO_SHOW_MS);
  if (!recording && !voiceOn())
    sfxPlay(SND_SHUTTER);
  Serial.printf("CAMERA photo %u bytes in %u ms\n", (unsigned)camLen, unsigned(millis() - t0));
  return true;
}

// XiaoZhi: uploads the photo with the question; the server answers with text.
String xiaozhiLook(const String &question) {
  if (!visionUrl.length())
    return "error: this XiaoZhi account has no vision service";
  static const char B[] = "----MOCHI_CAMERA_BOUNDARY";
  String head = String("--") + B + "\r\nContent-Disposition: form-data; name=\"question\"\r\n\r\n" + question +
                "\r\n--" + B + "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"camera.jpg\"\r\n"
                "Content-Type: image/jpeg\r\n\r\n";
  String tail = String("\r\n--") + B + "--\r\n";
  size_t len = head.length() + camLen + tail.length();
  uint8_t *body = (uint8_t *)ps_malloc(len);
  if (!body)
    return "error: out of memory";
  memcpy(body, head.c_str(), head.length());
  memcpy(body + head.length(), camJpeg, camLen);
  memcpy(body + head.length() + camLen, tail.c_str(), tail.length());
  uint32_t t0 = millis();
  WiFiClientSecure tls;
  WiFiClient plain;
  tls.setCACert(roots);
  HTTPClient h;
  h.setConnectTimeout(6000);
  h.setTimeout(20000);
  String out;
  int code = -1;
  // The server names an http address; the same one works encrypted.
  if (visionUrl.startsWith("http://api.xiaozhi.me/"))
    visionUrl.replace("http://", "https://");
  if (visionUrl.startsWith("https://") ? h.begin(tls, visionUrl) : h.begin(plain, visionUrl)) {
    h.addHeader("Device-Id", mac);
    h.addHeader("Client-Id", uuid);
    if (visionToken.length())
      h.addHeader("Authorization", "Bearer " + visionToken);
    h.addHeader("Content-Type", String("multipart/form-data; boundary=") + B);
    code = h.POST(body, len);
    if (code > 0)
      out = h.getString();
    h.end();
  }
  free(body);
  Serial.printf("VISION HTTP %d in %u ms, heap min %u KB\n", code, unsigned(millis() - t0),
                (unsigned)(ESP.getMinFreeHeap() >> 10));
  return code == 200 ? out : String("error: the photo could not be sent");
}

// Gemini: a picture model answers with text, which the live model then says. (Pictures
// sent into the live talk arrive after the answer has begun, so it made things up.)
#ifndef GEMINI_API_KEY
#define GEMINI_API_KEY ""
#endif
String geminiLook(const String &question) {
  static const char *const MODELS[] = {"gemini-3.5-flash-lite", "gemini-flash-lite-latest"};
  JsonDocument q;
  q = "Answer in one to three short sentences, only from this camera picture, and say so if it is unclear. " + question;
  String qs;
  serializeJson(q, qs);
  String head = String("{\"contents\":[{\"parts\":[{\"text\":") + qs +
                "},{\"inline_data\":{\"mime_type\":\"image/jpeg\",\"data\":\"";
  static const char Z[] = "\"}}]}]}";
  size_t max = head.length() + (camLen + 2) / 3 * 4 + sizeof(Z) + 1, n = 0;
  char *m = (char *)ps_malloc(max);
  if (!m)
    return "error: out of memory";
  memcpy(m, head.c_str(), head.length());
  mbedtls_base64_encode((unsigned char *)m + head.length(), max - head.length(), &n, camJpeg, camLen);
  memcpy(m + head.length() + n, Z, sizeof(Z));
  size_t len = head.length() + n + sizeof(Z) - 1;
  String out;
  for (const char *model : MODELS) {
    uint32_t t0 = millis();
    WiFiClientSecure tls;
    tls.setCACert(roots);
    HTTPClient h;
    h.setConnectTimeout(6000);
    h.setTimeout(10000);
    int code = -1;
    if (h.begin(tls, String("https://generativelanguage.googleapis.com/v1beta/models/") + model + ":generateContent")) {
      h.addHeader("Content-Type", "application/json");
      h.addHeader("x-goog-api-key", GEMINI_API_KEY);
      code = h.POST((uint8_t *)m, len);
      if (code == 200) {
        JsonDocument d;
        if (!deserializeJson(d, h.getString()))
          for (JsonObject p : d["candidates"][0]["content"]["parts"].as<JsonArray>())
            out += p["text"] | "";
      }
      h.end();
    }
    Serial.printf("VISION %s HTTP %d in %u ms, heap min %u KB\n", model, code, unsigned(millis() - t0),
                  (unsigned)(ESP.getMinFreeHeap() >> 10));
    if (out.length())
      break;
  }
  free(m);
  return out.length() ? "The camera shows: " + out : String("error: the picture could not be checked; say so, do not guess");
}

static const char LOOKAT_DESC[] =
    "Look through Mochi's camera and answer a question about what is in front of it. Call when the user asks "
    "what you see, what something is, how they look, or to read something.";
static const char PHOTO_DESC[] =
    "Take a photo of the user after a 3-2-1 countdown and show it on Mochi's screen. Call when they want a photo.";

String lookTool(const String &question) {
  if (!camPhoto())
    return "error: the camera is not connected";
  String q = question.length() ? question : String("What do you see? Answer briefly.");
  String r = gemini ? geminiLook(q) : xiaozhiLook(q);
  lastEvent = replyStartAt = millis(); // that took a while; the reply is still coming
  return r;
}

String photoTool() {
  if (!WiFi.softAPgetStationNum())
    return "error: the camera is not connected";
  photoCount = 4;
  photoNextAt = millis();
  return "The countdown starts when you stop talking. Say only: smile!";
}

// Countdown and photo, once MOCHI has stopped talking.
void camLoop() {
  if (!photoCount || int32_t(millis() - photoNextAt) < 0)
    return;
  if (speaking || (replyDueAt && millis() - photoNextAt < 8000))
    return;
  if (--photoCount) {
    facePhotoCount(photoCount);
    if (!recording)
      playTone(988, 70, 7000);
    photoNextAt = millis() + 900;
    return;
  }
  facePhotoCount(0);
  if (camPhoto())
    chatHeardAt = millis();
  else
    faceReact(G_CONFUSED, SRC_LOCAL);
}
