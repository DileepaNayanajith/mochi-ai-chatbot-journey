// MOCHI's eye: an ESP32-CAM (AI-Thinker) that joins the Wi-Fi MOCHI makes and
// gives it photos. No computer or internet is needed for this link.
//   GET /photo   takes a new photo, returns the JPEG
//   GET /live    the newest picture straight away, for live view
//   GET /screen  the last photo as 128x64 black/white dots for MOCHI's OLED (XBM order)
//   GET /status  small JSON
#include <Arduino.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_camera.h>
#include <img_converters.h>
#include <mbedtls/base64.h>
#if __has_include("../../MochiS3/src/link.h")
#include "../../MochiS3/src/link.h"
#else
#include "../../MochiS3/src/link.example.h"
#endif

#define PIN_FLASH_LED 4 // the bright white LED, on only when it is dark
#define PIN_RED_LED 33  // small LED on the back, active low: on = linked to MOCHI

// Light by PWM, below full power: it shares the 5 V supply with the servos and gets hot.
#define LIGHT_PHOTO 200 // of 255, for less than a second
#define LIGHT_LIVE 25   // stays on during a live view in the dark
#define DARK_BELOW 45   // average brightness 0-255 of a picture, after the camera's own correction
#define DIM_BELOW 150   // also dark when the camera already amplifies as much as it can: a room at night
#define GAIN_HIGH 200   // OV5640 gain, 16 = 1x

WebServer web(80);
bool camOk = false;
uint8_t *photo = nullptr; // last photo
size_t photoLen = 0;
uint8_t screenBits[1024];

int lightNow = 0, lastLuma = -1, lastGain = 0;
uint32_t liveAt = 0;

void light(int level) {
  if (level == lightNow)
    return;
  for (int from = lightNow, i = 1; i <= 8; i++) { // in steps, so the supply does not dip
    ledcWrite(PIN_FLASH_LED, from + (level - from) * i / 8);
    delay(3);
  }
  lightNow = level;
  Serial.printf("LIGHT %d\n", level);
}

// Average brightness of a picture, from a small copy. -1 = could not tell.
int luma(const camera_fb_t *f) {
  int w = f->width / 8, h = f->height / 8;
  static uint8_t *rgb = nullptr;
  if (!rgb)
    rgb = (uint8_t *)ps_malloc((800 / 8 + 8) * (600 / 8 + 8) * 2);
  if (!rgb || f->width > 800 || !jpg2rgb565(f->buf, f->len, rgb, JPG_SCALE_8X))
    return -1;
  uint32_t sum = 0;
  for (int i = 0; i < w * h; i++) {
    uint16_t v = rgb[i * 2 + 1] << 8 | rgb[i * 2];
    sum += (77 * ((v >> 11) << 3) + 150 * ((v >> 5 & 63) << 2) + 29 * ((v & 31) << 3)) >> 8;
  }
  return sum / (w * h);
}

bool isDark(const camera_fb_t *f) {
  sensor_t *s = esp_camera_sensor_get();
  lastLuma = luma(f);
  lastGain = 0;
  if (s->id.PID == OV5640_PID)
    lastGain = (s->get_reg(s, 0x350A, 0x03) << 8) | s->get_reg(s, 0x350B, 0xFF);
  return lastLuma >= 0 && (lastLuma < DARK_BELOW || (lastGain >= GAIN_HIGH && lastLuma < DIM_BELOW));
}

bool cameraBegin() {
  camera_config_t c = {};
  c.pin_pwdn = 32;
  c.pin_reset = -1;
  c.pin_xclk = 0;
  c.pin_sccb_sda = 26;
  c.pin_sccb_scl = 27;
  c.pin_d7 = 35;
  c.pin_d6 = 34;
  c.pin_d5 = 39;
  c.pin_d4 = 36;
  c.pin_d3 = 21;
  c.pin_d2 = 19;
  c.pin_d1 = 18;
  c.pin_d0 = 5;
  c.pin_vsync = 25;
  c.pin_href = 23;
  c.pin_pclk = 22;
  c.xclk_freq_hz = 20000000;
  c.ledc_timer = LEDC_TIMER_0;
  c.ledc_channel = LEDC_CHANNEL_0;
  c.pixel_format = PIXFORMAT_JPEG;
  bool ps = psramFound();
  c.frame_size = ps ? FRAMESIZE_VGA : FRAMESIZE_QVGA;
  c.jpeg_quality = 12;
  c.fb_count = ps ? 2 : 1;
  c.fb_location = ps ? CAMERA_FB_IN_PSRAM : CAMERA_FB_IN_DRAM;
  c.grab_mode = ps ? CAMERA_GRAB_LATEST : CAMERA_GRAB_WHEN_EMPTY;
  esp_err_t e = esp_camera_init(&c);
  if (e != ESP_OK) {
    Serial.printf("CAMERA init failed: 0x%x (check the ribbon cable)\n", e);
    return false;
  }
  sensor_t *s = esp_camera_sensor_get();
  if (s->id.PID == OV5640_PID) {
    s->set_vflip(s, 1); // this sensor sits the other way round; without it text is mirrored
    s->set_ae_level(s, 2);
    s->set_reg(s, 0x3A18, 0x03, 0x01); // may amplify 31x instead of 15x: rooms at night were too dark
    s->set_reg(s, 0x3A19, 0xFF, 0xF8);
    s->set_reg(s, 0x5584, 0xFF, 0x38); // least colour when it amplifies; pictures turned grey without it
  }
  Serial.printf("CAMERA ready: sensor 0x%04x, PSRAM %u KB\n", s->id.PID, unsigned(ESP.getPsramSize() >> 10));
  return true;
}

// Scales the middle of the photo to 128x64 and dithers it, with the contrast stretched.
bool makeScreen() {
  int w = 0, h = 0;
  if (photoLen < 200)
    return false;
  for (size_t i = 2; i + 9 < photoLen; i++) // JPEG size from the SOF0 marker
    if (photo[i] == 0xFF && photo[i + 1] == 0xC0) {
      h = photo[i + 5] << 8 | photo[i + 6];
      w = photo[i + 7] << 8 | photo[i + 8];
      break;
    }
  if (!w || !h)
    return false;
  int sw = w / 4, sh = h / 4; // decoded at a quarter of the size
  uint8_t *rgb = (uint8_t *)ps_malloc((sw + 8) * (sh + 8) * 2);
  if (!rgb)
    return false;
  bool ok = jpg2rgb565(photo, photoLen, rgb, JPG_SCALE_4X);
  static float g[64][128];
  if (ok) {
    int ch = min(sh, sw / 2), y0 = (sh - ch) / 2;
    int hist[256] = {};
    for (int y = 0; y < 64; y++)
      for (int x = 0; x < 128; x++) {
        const uint8_t *p = rgb + ((y0 + y * ch / 64) * sw + x * sw / 128) * 2;
        uint16_t v = p[1] << 8 | p[0];
        int l = (77 * ((v >> 11) << 3) + 150 * ((v >> 5 & 63) << 2) + 29 * ((v & 31) << 3)) >> 8;
        g[y][x] = l;
        hist[l]++;
      }
    int lo = 0, hi = 255;
    for (int n = 0; lo < 255 && (n += hist[lo]) < 300;)
      lo++;
    for (int n = 0; hi > 0 && (n += hist[hi]) < 300;)
      hi--;
    float k = 255.0f / max(30, hi - lo);
    memset(screenBits, 0, sizeof(screenBits));
    for (int y = 0; y < 64; y++)
      for (int x = 0; x < 128; x++)
        g[y][x] = constrain((g[y][x] - lo) * k, 0.0f, 255.0f);
    for (int y = 0; y < 64; y++) // Floyd-Steinberg
      for (int x = 0; x < 128; x++) {
        bool on = g[y][x] > 127;
        float err = g[y][x] - (on ? 255 : 0);
        if (on)
          screenBits[y * 16 + x / 8] |= 1 << (x & 7);
        if (x < 127)
          g[y][x + 1] += err * 7 / 16;
        if (y < 63) {
          if (x)
            g[y + 1][x - 1] += err * 3 / 16;
          g[y + 1][x] += err * 5 / 16;
          if (x < 127)
            g[y + 1][x + 1] += err / 16;
        }
      }
  }
  free(rgb);
  return ok;
}

bool takePhoto() {
  if (!camOk && !(camOk = cameraBegin()))
    return false;
  for (int i = 0; i < 2; i++) // drop frames from before the request
    if (camera_fb_t *old = esp_camera_fb_get())
      esp_camera_fb_return(old);
  camera_fb_t *f = esp_camera_fb_get();
  int before = lightNow; // a live view may have it on already
  if (f && (before || isDark(f))) {
    esp_camera_fb_return(f);
    light(LIGHT_PHOTO);
    for (uint32_t t0 = millis(); millis() - t0 < 600;) // the exposure adapts to the light
      if ((f = esp_camera_fb_get()))
        esp_camera_fb_return(f);
    f = esp_camera_fb_get();
  }
  bool lit = lightNow == LIGHT_PHOTO;
  light(before);
  if (!f)
    return false;
  free(photo);
  photo = (uint8_t *)(psramFound() ? ps_malloc(f->len) : malloc(f->len));
  photoLen = photo ? f->len : 0;
  if (photo)
    memcpy(photo, f->buf, f->len);
  Serial.printf("PHOTO %ux%u, %u bytes, brightness %d, gain %d, light %s\n", f->width, f->height, (unsigned)f->len, lastLuma,
                lastGain, lit ? "on" : "off");
  esp_camera_fb_return(f);
  return photo && makeScreen();
}

void setup() {
  ledcAttachChannel(PIN_FLASH_LED, 5000, 8, 4); // the camera uses channel 0
  ledcWrite(PIN_FLASH_LED, 0);
  pinMode(PIN_RED_LED, OUTPUT);
  digitalWrite(PIN_RED_LED, HIGH);
  Serial.begin(115200);
  Serial.println("\n=== MOCHI CAM 1.1 ===");
  camOk = cameraBegin();
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.config(IPAddress(192, 168, 4, 10), IPAddress(192, 168, 4, 1), IPAddress(255, 255, 255, 0));
  if (strlen(LINK_NAME))
    WiFi.begin(LINK_NAME, LINK_PASS);
  web.on("/photo", [] {
    if (!takePhoto())
      return web.send(503, "text/plain", "camera error");
    web.send_P(200, "image/jpeg", (const char *)photo, photoLen);
  });
  web.on("/live", [] {
    camera_fb_t *f = camOk ? esp_camera_fb_get() : nullptr;
    if (!f)
      return web.send(503, "text/plain", "camera error");
    web.send_P(200, "image/jpeg", (const char *)f->buf, f->len);
    // Once on, the light stays on until the live view ends; checking again would make it blink.
    static uint32_t checkedAt = 0;
    static int dark = 0;
    if (!lightNow && millis() - checkedAt > 1000) {
      checkedAt = millis();
      dark = isDark(f) ? dark + 1 : 0;
      if (dark >= 2) { // not for a hand passing the lens
        dark = 0;
        light(LIGHT_LIVE);
      }
    }
    esp_camera_fb_return(f);
    liveAt = millis();
  });
  web.on("/screen", [] {
    if (!photoLen)
      return web.send(404, "text/plain", "no photo yet");
    web.send_P(200, "application/octet-stream", (const char *)screenBits, sizeof(screenBits));
  });
  web.on("/status", [] {
    web.send(200, "application/json", String("{\"camera\":") + (camOk ? "true" : "false") + ",\"rssi\":" + WiFi.RSSI() +
                                          ",\"brightness\":" + lastLuma + ",\"gain\":" + lastGain + ",\"light\":" + lightNow + "}");
  });
  web.begin();
}

void loop() {
  web.handleClient();
  if (lightNow && millis() - liveAt > 3000)
    light(0);
  static bool linked = false;
  static uint32_t triedAt = 0;
  bool now = WiFi.status() == WL_CONNECTED;
  if (now != linked) {
    linked = now;
    digitalWrite(PIN_RED_LED, now ? LOW : HIGH);
    Serial.printf("LINK %s\n", now ? "connected to MOCHI" : "lost");
  }
  if (!now && strlen(LINK_NAME) && millis() - triedAt > 15000) {
    triedAt = millis();
    WiFi.disconnect();
    WiFi.begin(LINK_NAME, LINK_PASS);
  }
  if (Serial.available()) {
    String v = Serial.readStringUntil('\n');
    v.trim();
    if (v == "light") { // test: the lamp at photo power for a second
      light(LIGHT_PHOTO);
      delay(1000);
      light(0);
    } else if (v == "photo") // test over USB: prints the photo as base64
      if (takePhoto()) {
        auto dump = [](const char *name, const uint8_t *p, size_t n) {
          Serial.printf("BEGIN %s\n", name);
          for (size_t i = 0; i < n; i += 57) {
            unsigned char line[80];
            size_t o;
            mbedtls_base64_encode(line, sizeof(line), &o, p + i, min<size_t>(57, n - i));
            Serial.write(line, o);
            Serial.println();
          }
          Serial.printf("END %s\n", name);
        };
        dump("jpg", photo, photoLen);
        dump("screen", screenBits, sizeof(screenBits));
      } else
        Serial.println("PHOTO failed");
  }
  delay(2);
}
