// Small MOCHI: ESP32-C3 SuperMini, 0.96" SSD1306 OLED and TTP223 touch sensor.
// Robot eyes, and a phone page over MOCHI's own Wi-Fi to change the face or show a photo.
#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include "esp_mac.h"
#include "esp_sleep.h"
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

#define FW_VERSION "1.0.0"
#define SCREEN_W 128
#define SCREEN_H 64


Adafruit_SSD1306 display(SCREEN_W, SCREEN_H, &Wire, -1);
Preferences prefs;

// Made once per robot and kept in flash. Hold the touch sensor to see them on the screen.
String apName, apPass;
unsigned long infoUntil = 0;

// Recommended wiring: SDA 4, SCL 5, touch 3. Robots wired differently still work, because the
// screen is searched for and any free pin that goes from low to high counts as the sensor.
const uint8_t FREE_PINS[] = {3, 4, 5, 8, 9, 6, 7, 10, 0, 1, 2, 20, 21};
int sdaPin = -1, sclPin = -1, touchPin = -1;
struct TouchInput { uint8_t pin; bool wasLow; unsigned long highSince; };
TouchInput touchInputs[sizeof(FREE_PINS)];
uint8_t touchCount = 0;
bool touching = false, holdDone = false;
unsigned long touchStart = 0, nextOledTry = 0;
uint8_t tapFace = 0;
unsigned long tapUntil = 0;

WebServer server(80);

bool imageMode = false;

bool screenOff = false;
bool oledReady = false;
bool storageReady = false;
bool standbyPending = false;
unsigned long standbyAt = 0;
uint8_t imgBuf[1024];

uint8_t imgAnim = 4;
bool animActive = false;
uint8_t animType = 0;
uint8_t autoIdx = 0;
unsigned long animStart = 0;
unsigned long nextImgAnim = 0;
const unsigned long ANIM_GAP = 5000;

const int EYE_W = 36;
const int EYE_H = 40;
const int EYE_R = 10;
const int EYE_LX = 20;
const int EYE_RX = 72;
const int EYE_CY = 30;

float lookX = 0, lookY = 0;
float tgtX = 0, tgtY = 0;
unsigned long nextLook = 0;
unsigned long nextBlink = 0;
unsigned long blinkStart = 0;
bool blinking = false;
unsigned long lastFrame = 0;

enum Mood { MOOD_NORMAL = 0, MOOD_ANGRY, MOOD_FUNNY, MOOD_LOVE, MOOD_SLEEPY, MOOD_SAD };
Mood mood = MOOD_NORMAL;
Mood lastMood = MOOD_NORMAL;
unsigned long nextMoodAt = 0;
unsigned long moodEnd = 0;
int funnyStyle = 0;

uint8_t faceSel = 0;
const Mood SEL_MOOD[8] = { MOOD_NORMAL, MOOD_NORMAL, MOOD_ANGRY, MOOD_FUNNY,
                           MOOD_FUNNY, MOOD_LOVE, MOOD_SLEEPY, MOOD_SAD };

const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>MOCHI</title>
<style>
  body{font-family:system-ui,sans-serif;background:#10141a;color:#e8eef5;margin:0;padding:16px;max-width:480px;margin:auto}
  h2{margin:0 0 4px}
  h3{margin:18px 0 6px;font-size:16px}
  p.sub{margin:0 0 10px;color:#8fa1b3;font-size:13px}
  .btns{display:flex;gap:8px;margin-bottom:12px}
  label.btn,button{flex:1;text-align:center;background:#2563eb;color:#fff;border:0;border-radius:10px;padding:12px 8px;font-size:15px;cursor:pointer}
  label.btn.alt{background:#7c3aed}
  button.go{background:#16a34a;width:100%;margin-top:6px}
  button.eyes{background:#475569;width:100%;margin-top:14px}
  input[type=file]{display:none}
  canvas{width:100%;image-rendering:pixelated;background:#000;border:2px solid #334155;border-radius:6px;display:block;aspect-ratio:2/1}
  .row{display:flex;align-items:center;gap:10px;margin:10px 0;font-size:14px}
  .row span{width:90px;color:#8fa1b3}
  .row input[type=range]{flex:1}
  select{background:#1e293b;color:#fff;border:1px solid #334155;border-radius:6px;padding:6px}
  hr{border:0;border-top:1px solid #334155;margin:18px 0 4px}
  .chips{display:grid;grid-template-columns:repeat(2,1fr);gap:8px}
  .chips button{background:#1e293b;border:1px solid #334155;padding:10px 6px;font-size:14px}
  .chips button.on{background:#2563eb;border-color:#93c5fd}
  .chips button.wide{grid-column:span 2}
  .chips button.warn{background:#7f1d1d;border-color:#ef4444}
  #st{margin-top:10px;font-size:14px;min-height:20px;color:#fbbf24}
</style>
</head>
<body>
<h2>MOCHI</h2>
<p class="sub">Pick a photo &rarr; convert to 128x64 &rarr; send to OLED</p>

<div class="btns">
  <label class="btn">📷 Camera
    <input type="file" id="cam" accept="image/*" capture="environment">
  </label>
  <label class="btn alt">🖼 Gallery
    <input type="file" id="gal" accept="image/*">
  </label>
</div>

<canvas id="cv" width="128" height="64"></canvas>

<div class="row"><span>Contrast</span><input type="range" id="con" min="0.5" max="3" step="0.05" value="1.2"></div>
<div class="row"><span>Brightness</span><input type="range" id="bri" min="-100" max="100" step="1" value="0"></div>
<div class="row"><span>Fit</span>
  <select id="fit">
    <option value="cover">Cover (crop)</option>
    <option value="contain">Contain (full image)</option>
    <option value="stretch">Stretch</option>
  </select>
</div>
<div class="row"><label><input type="checkbox" id="dith" checked> Dithering (shading)</label>
  <label><input type="checkbox" id="inv"> Invert</label></div>

<button class="go" id="send">⬆ Send to OLED</button>

<hr>
<h3>Photo animation</h3>
<p class="sub">Plays after 5 seconds of still display while a photo is on the OLED.</p>
<div class="chips" id="animBox"></div>

<h3>Robot face animation</h3>
<p class="sub">Used while the robot eyes are showing. Pick one, or Auto for random moods.</p>
<div class="chips" id="faceBox"></div>

<h3>Power</h3>
<p class="sub">Screen OFF keeps WiFi on, so you can turn it back on here. Standby is deep sleep for maximum battery saving: WiFi turns off and you wake it by touching MOCHI.</p>
<div class="chips">
  <button id="scrOff">🌙 Screen OFF</button>
  <button id="scrOn">☀ Screen ON</button>
  <button id="stby" class="wide warn">🔋 Standby (deep sleep)</button>
</div>

<button class="eyes" id="eyes">👀 Robot Eyes</button>
<div id="st"></div>

<script>
const W=128,H=64;
const cv=document.getElementById('cv');
const ctx=cv.getContext('2d',{willReadFrequently:true});
ctx.imageSmoothingEnabled=true;
ctx.imageSmoothingQuality='high';
const $=id=>document.getElementById(id);
const st=t=>$('st').textContent=t;
let img=null;
const bytes=new Uint8Array(1024);

function loadFile(f){
  if(!f) return;
  const i=new Image();
  const url=URL.createObjectURL(f);
  i.onload=()=>{URL.revokeObjectURL(url);img=i;render();st('Image ready. Adjust settings, then send.');};
  i.onerror=()=>{URL.revokeObjectURL(url);st('Could not open this photo. Try a JPEG or PNG.');};
  i.src=url;
}
$('cam').onchange=e=>loadFile(e.target.files[0]);
$('gal').onchange=e=>loadFile(e.target.files[0]);
['con','bri','fit','dith','inv'].forEach(id=>$(id).oninput=render);

function render(){
  if(!img) return;
  ctx.fillStyle='#000';ctx.fillRect(0,0,W,H);
  const fit=$('fit').value;
  if(fit==='stretch'){
    ctx.drawImage(img,0,0,W,H);
  }else{
    const s=fit==='cover'?Math.max(W/img.width,H/img.height):Math.min(W/img.width,H/img.height);
    const dw=img.width*s, dh=img.height*s;
    ctx.drawImage(img,(W-dw)/2,(H-dh)/2,dw,dh);
  }
  const d=ctx.getImageData(0,0,W,H);
  const px=d.data;
  const c=+$('con').value, b=+$('bri').value;
  const g=new Float32Array(W*H);
  for(let i=0;i<W*H;i++){
    let v=0.299*px[i*4]+0.587*px[i*4+1]+0.114*px[i*4+2];
    v=(v-128)*c+128+b;
    g[i]=v<0?0:(v>255?255:v);
  }
  const bit=new Uint8Array(W*H);
  if($('dith').checked){
    for(let y=0;y<H;y++)for(let x=0;x<W;x++){
      const i=y*W+x, old=g[i], nw=old<128?0:255;
      bit[i]=nw?1:0;
      const err=old-nw;
      if(x+1<W) g[i+1]+=err*7/16;
      if(y+1<H){
        if(x>0) g[i+W-1]+=err*3/16;
        g[i+W]+=err*5/16;
        if(x+1<W) g[i+W+1]+=err/16;
      }
    }
  }else{
    for(let i=0;i<W*H;i++) bit[i]=g[i]>=128?1:0;
  }
  if($('inv').checked) for(let i=0;i<W*H;i++) bit[i]^=1;

  bytes.fill(0);
  for(let y=0;y<H;y++)for(let x=0;x<W;x++){
    const i=y*W+x, v=bit[i];
    if(v) bytes[y*16+(x>>3)]|=(0x80>>(x&7));
    const o=i*4, c8=v?255:0;
    px[o]=px[o+1]=px[o+2]=c8; px[o+3]=255;
  }
  ctx.putImageData(d,0,0);
}

$('send').onclick=async()=>{
  if(!img){st('Pick a photo first.');return;}
  const hex=Array.from(bytes,b=>b.toString(16).padStart(2,'0')).join('');
  st('Sending...');
  try{
    const r=await fetch('/upload',{method:'POST',headers:{'Content-Type':'text/plain'},body:hex});
    st((r.ok?'✅ ':'❌ ')+await r.text());
  }catch(e){st('❌ Connection error. Is your phone connected to the MOCHI WiFi?');}
};
async function command(url){
  const r=await fetch(url,{method:'POST'});
  if(!r.ok) throw new Error(await r.text());
  return r.text();
}
$('eyes').onclick=async()=>{
  try{await command('/eyes');st('👀 Robot eyes are back.');}
  catch(e){st('❌ '+e.message);}
};

// ----- power buttons -----
async function pw(m,msg){
  try{await command('/power?m='+m);st(msg);}
  catch(e){st('❌ '+e.message);}
}
$('scrOff').onclick=()=>pw('off','🌙 Screen is OFF. Tap Screen ON to turn it back on.');
$('scrOn').onclick=()=>pw('on','☀ Screen is ON.');
$('stby').onclick=()=>{
  if(confirm('Go to standby? WiFi will turn off. Touch MOCHI to wake it up.'))
    pw('standby','🔋 Standby requested. Touch MOCHI to wake it.');
};

// ----- option chips (animation selectors) -----
function mark(box,v){[...box.children].forEach(b=>b.classList.toggle('on',+b.dataset.v===v));}
function chips(boxId,url,labels,msg){
  const box=$(boxId);
  labels.forEach((t,i)=>{
    const b=document.createElement('button');
    b.textContent=t; b.dataset.v=i;
    b.onclick=async()=>{
      try{const v=await command(url+'?m='+i);mark(box,+v);st(msg+': '+t.replace(/^\S+\s/,''));}
      catch(e){st('❌ '+e.message);}
    };
    box.appendChild(b);
  });
  fetch(url,{cache:'no-store'}).then(r=>{if(r.ok)return r.text();}).then(v=>{if(v!==undefined) mark(box,+v);}).catch(()=>{});
}
chips('animBox','/anim',['⏹ Static','😉 Blink','↔ Slide','🔍 Zoom','🔀 Auto (cycle)'],'Photo animation');
chips('faceBox','/face',['🔀 Auto (random)','😐 Normal','😠 Angry','😄 Funny - Happy','🤪 Funny - Wacky','😍 Love','😴 Sleepy','😢 Sad'],'Robot face');
</script>
</body>
</html>
)rawliteral";

int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

bool reached(unsigned long now, unsigned long deadline) {
  return static_cast<int32_t>(now - deadline) >= 0;
}

void showSavedImage() {
  if (!oledReady || screenOff) return;
  display.clearDisplay();
  display.drawBitmap(0, 0, imgBuf, SCREEN_W, SCREEN_H, SSD1306_WHITE);
  display.display();
}

bool goToEyes() {
  if (imageMode && (!storageReady || !prefs.putBool("img", false))) return false;
  imageMode = false;
  animActive = false;
  blinking = false;
  unsigned long now = millis();
  mood = MOOD_NORMAL;
  nextBlink = now + 1500;
  nextLook = now + 500;
  nextMoodAt = now + random(5000, 9000);
  return true;
}

void handleRoot() {
  server.send_P(200, "text/html; charset=utf-8", INDEX_HTML);
}

void handleUpload() {
  const String hex = server.arg("plain");
  if (hex.length() != sizeof(imgBuf) * 2) {
    server.send(400, "text/plain", "Expected 2048 hexadecimal characters.");
    return;
  }
  uint8_t candidate[sizeof(imgBuf)];
  for (size_t i = 0; i < sizeof(candidate); ++i) {
    const int hi = hexVal(hex[2 * i]);
    const int lo = hexVal(hex[2 * i + 1]);
    if (hi < 0 || lo < 0) {
      server.send(400, "text/plain", "Invalid hexadecimal character.");
      return;
    }
    candidate[i] = (hi << 4) | lo;
  }
  if (!storageReady ||
      prefs.putBytes("bmp", candidate, sizeof(candidate)) != sizeof(candidate) ||
      (!imageMode && !prefs.putBool("img", true))) {
    server.send(500, "text/plain", "Could not save photo to flash.");
    return;
  }
  memcpy(imgBuf, candidate, sizeof(imgBuf));
  imageMode = true;
  animActive = false;
  nextImgAnim = millis() + ANIM_GAP;
  showSavedImage();
  server.send(200, "text/plain", screenOff ? "Photo saved. Turn the screen on to see it." :
              oledReady ? "Photo saved and displayed." : "Photo saved. OLED unavailable.");
}

void handleEyes() {
  if (!goToEyes()) {
    server.send(500, "text/plain", "Could not save robot eyes mode.");
    return;
  }
  server.send(200, "text/plain", "OK");
}

int requestedOption(int maxOption) {
  const String m = server.arg("m");
  if (m.length() != 1 || m[0] < '0' || m[0] > '0' + maxOption) return -1;
  return m[0] - '0';
}

bool saveOption(const char* key, int value, uint8_t current) {
  if (value < 0) {
    server.send(400, "text/plain", "Invalid setting.");
    return false;
  }
  if (value != current && (!storageReady || !prefs.putUChar(key, value))) {
    server.send(500, "text/plain", "Could not save setting.");
    return false;
  }
  return true;
}

void handleAnim() {
  if (server.method() == HTTP_POST) {
    const int m = requestedOption(4);
    if (!saveOption("anim", m, imgAnim)) return;
    imgAnim = m;
    animActive = false;
    nextImgAnim = millis() + ANIM_GAP;
    if (imageMode) showSavedImage();
  }
  server.send(200, "text/plain", String(imgAnim));
}

void handleFace() {
  if (server.method() == HTTP_POST) {
    const int m = requestedOption(7);
    if (!saveOption("face", m, faceSel)) return;
    faceSel = m;
    if (faceSel == 0) {
      mood = MOOD_NORMAL;
      nextMoodAt = millis() + 2000;
    }
  }
  server.send(200, "text/plain", String(faceSel));
}

void turnScreenOff() {
  screenOff = true;
  animActive = false;
  if (oledReady) display.ssd1306_command(SSD1306_DISPLAYOFF);
}

void turnScreenOn() {
  if (oledReady) display.ssd1306_command(SSD1306_DISPLAYON);
  screenOff = false;
  animActive = false;
  nextImgAnim = millis() + ANIM_GAP;
  if (imageMode) showSavedImage();
}

void goStandby() {
  if (oledReady) {
    display.clearDisplay();
    display.display();
    display.ssd1306_command(SSD1306_DISPLAYOFF);
  }
  server.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_OFF);
  esp_deep_sleep_start();
}

void handlePower() {
  String m = server.arg("m");
  if (m == "off") {
    turnScreenOff();
  } else if (m == "on") {
    turnScreenOn();
  } else if (m == "standby") {
    if (touchPin < 0) {
      server.send(409, "text/plain", "Touch MOCHI once first, so it knows how to wake up.");
      return;
    }
    if (touchPin > 5) {
      server.send(409, "text/plain", "The touch sensor must be on GPIO 0 to 5 to wake MOCHI. Use Screen OFF instead.");
      return;
    }
    const esp_err_t err = esp_sleep_enable_gpio_wakeup_on_hp_periph_powerdown(
        1ULL << touchPin, ESP_GPIO_WAKEUP_GPIO_HIGH);
    if (err != ESP_OK) {
      Serial.printf("Standby wake setup failed: %s\n", esp_err_to_name(err));
      server.send(500, "text/plain", "Could not set up waking by touch.");
      return;
    }
    standbyPending = true;
    standbyAt = millis() + 800;
    server.send(200, "text/plain", "standby");
    return;
  } else {
    server.send(400, "text/plain", "Invalid power mode.");
    return;
  }
  standbyPending = false;
  server.send(200, "text/plain", screenOff ? "off" : "on");
}

void drawScaledImage(float s) {
  int dw = (int)(SCREEN_W * s);
  int dh = (int)(SCREEN_H * s);
  if (dw < 1) dw = 1;
  if (dh < 1) dh = 1;
  int x0 = (SCREEN_W - dw) / 2;
  int y0 = (SCREEN_H - dh) / 2;
  for (int y = 0; y < dh; y++) {
    int sy = (y * SCREEN_H) / dh;
    for (int x = 0; x < dw; x++) {
      int sx = (x * SCREEN_W) / dw;
      if (imgBuf[sy * 16 + (sx >> 3)] & (0x80 >> (sx & 7))) {
        display.drawPixel(x0 + x, y0 + y, SSD1306_WHITE);
      }
    }
  }
}

void startImgAnim(unsigned long now) {
  if (imgAnim == 4) {
    animType = (autoIdx % 3) + 1;
    autoIdx++;
  } else {
    animType = imgAnim;
  }
  animActive = true;
  animStart = now;
}

void runImgAnim(unsigned long now) {
  unsigned long t = now - animStart;
  bool done = false;

  display.clearDisplay();

  if (animType == 1) {

    const unsigned long D = 360;
    if (t >= D) {
      done = true;
    } else {
      float c;
      if (t < 150)      c = t / 150.0f;
      else if (t < 210) c = 1.0f;
      else              c = 1.0f - (t - 210) / 150.0f;
      display.drawBitmap(0, 0, imgBuf, SCREEN_W, SCREEN_H, SSD1306_WHITE);
      int cover = (int)(c * 32);
      if (cover > 0) {
        display.fillRect(0, 0, SCREEN_W, cover, SSD1306_BLACK);
        display.fillRect(0, SCREEN_H - cover, SCREEN_W, cover, SSD1306_BLACK);
      }
    }
  } else if (animType == 2) {

    const unsigned long D = 900;
    if (t >= D) {
      done = true;
    } else {
      int x;
      if (t < 450) {
        float p = t / 450.0f;
        x = (int)(SCREEN_W * p * p);
      } else {
        float p = (t - 450) / 450.0f;
        x = -SCREEN_W + (int)(SCREEN_W * (1.0f - (1.0f - p) * (1.0f - p)));
      }
      display.drawBitmap(x, 0, imgBuf, SCREEN_W, SCREEN_H, SSD1306_WHITE);
    }
  } else {

    const unsigned long D = 700;
    if (t >= D) {
      done = true;
    } else {
      float p = t / (float)D;
      float s = 0.05f + 0.95f * (1.0f - (1.0f - p) * (1.0f - p));
      drawScaledImage(s);
    }
  }

  if (done) {
    showSavedImage();
    animActive = false;
    nextImgAnim = now + ANIM_GAP;
    return;
  }
  display.display();
}

void drawEye(int x, int top, int w, int h) {
  int r = EYE_R;
  if (r > h / 2) r = h / 2;
  if (r > w / 2) r = w / 2;
  display.fillRoundRect(x, top, w, h, r, SSD1306_WHITE);
}

void drawHeart(int cx, int cy, int s) {
  int r = s / 2;
  display.fillCircle(cx - r, cy - r / 2, r, SSD1306_WHITE);
  display.fillCircle(cx + r, cy - r / 2, r, SSD1306_WHITE);
  display.fillTriangle(cx - s, cy - r / 3, cx + s, cy - r / 3, cx, cy + s, SSD1306_WHITE);
}

void updateMood(unsigned long now) {
  if (tapUntil && !reached(now, tapUntil)) return;
  tapUntil = 0;
  if (faceSel != 0) {
    mood = SEL_MOOD[faceSel];
    funnyStyle = (faceSel == 4) ? 1 : 0;
    return;
  }

  if (mood == MOOD_NORMAL) {
    if (reached(now, nextMoodAt)) {
      Mood m;
      do { m = (Mood)random(1, 6); } while (m == lastMood);
      mood = m;
      lastMood = m;
      funnyStyle = random(0, 2);
      moodEnd = now + random(2800, 5000);
    }
  } else if (reached(now, moodEnd)) {
    mood = MOOD_NORMAL;
    nextMoodAt = now + random(6000, 14000);
  }
}

void drawEyes() {
  unsigned long now = millis();
  updateMood(now);

  if (reached(now, nextLook)) {
    tgtX = random(-10, 11);
    tgtY = random(-6, 7);
    if (random(0, 4) == 0) { tgtX = 0; tgtY = 0; }
    nextLook = now + random(1200, 3500);
  }
  lookX += (tgtX - lookX) * 0.25f;
  lookY += (tgtY - lookY) * 0.25f;

  int h = EYE_H;
  if (!blinking && reached(now, nextBlink)) {
    blinking = true;
    blinkStart = now;
  }
  if (blinking) {
    unsigned long t = now - blinkStart;
    if (t < 80)       h = EYE_H - (36 * t) / 80;
    else if (t < 160) h = 4 + (36 * (t - 80)) / 80;
    else {
      blinking = false;
      nextBlink = now + random(2000, 5500);
      if (random(0, 5) == 0) nextBlink = now + 250;
    }
  }
  if (h < 4) h = 4;

  display.clearDisplay();

  if (mood == MOOD_NORMAL) {
    int cy = EYE_CY + (int)lookY;
    int top = cy - h / 2;
    drawEye(EYE_LX + (int)lookX, top, EYE_W, h);
    drawEye(EYE_RX + (int)lookX, top, EYE_W, h);

  } else if (mood == MOOD_ANGRY) {
    int shake = random(-1, 2);
    int cy = EYE_CY + 3;
    int top = cy - h / 2;
    int lx = EYE_LX + (int)(lookX / 3) + shake;
    int rx = EYE_RX + (int)(lookX / 3) + shake;
    int slant = (22 * h) / EYE_H;
    drawEye(lx, top, EYE_W, h);
    drawEye(rx, top, EYE_W, h);

    display.fillTriangle(lx - 1, top - 1, lx + EYE_W + 1, top - 1, lx + EYE_W + 1, top + slant, SSD1306_BLACK);
    display.fillTriangle(rx - 1, top - 1, rx + EYE_W + 1, top - 1, rx - 1, top + slant, SSD1306_BLACK);

  } else if (mood == MOOD_FUNNY) {
    if (funnyStyle == 0) {

      int cy = EYE_CY + (int)(3 * sin(now / 120.0));
      int lcx = EYE_LX + EYE_W / 2;
      int rcx = EYE_RX + EYE_W / 2;
      drawEye(EYE_LX, cy - 20, EYE_W, 40);
      drawEye(EYE_RX, cy - 20, EYE_W, 40);
      display.fillCircle(lcx, cy + 14, 15, SSD1306_BLACK);
      display.fillCircle(rcx, cy + 14, 15, SSD1306_BLACK);
    } else {

      bool swap = ((now / 450) % 2) == 0;
      int wig = (int)(2 * sin(now / 60.0));
      int lw = swap ? 36 : 26, lh = swap ? 40 : 22;
      int rw = swap ? 26 : 36, rh = swap ? 22 : 40;
      drawEye(38 - lw / 2, EYE_CY - lh / 2 + wig, lw, lh);
      drawEye(90 - rw / 2, EYE_CY - rh / 2 - wig, rw, rh);
    }

  } else if (mood == MOOD_LOVE) {

    int s = (int)(15 + 3 * sin(now / 120.0));
    drawHeart(EYE_LX + EYE_W / 2, EYE_CY - 3, s);
    drawHeart(EYE_RX + EYE_W / 2, EYE_CY - 3, s);

  } else if (mood == MOOD_SLEEPY) {

    int eh = 30;
    int cy = EYE_CY + 4;
    int top = cy - eh / 2;
    int droop = 10 + (int)(10 * (0.5 + 0.5 * sin(now / 500.0)));
    drawEye(EYE_LX, top, EYE_W, eh);
    drawEye(EYE_RX, top, EYE_W, eh);
    display.fillRect(EYE_LX - 1, top - 1, EYE_W + 2, droop + 1, SSD1306_BLACK);
    display.fillRect(EYE_RX - 1, top - 1, EYE_W + 2, droop + 1, SSD1306_BLACK);
    int zp = (now / 60) % 40;
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);
    display.setCursor(100, 14 - zp / 4);
    display.print("z");
    display.setTextSize(2);
    display.setCursor(110, 8 - zp / 5);
    display.print("Z");

  } else {

    int cy = EYE_CY - 2;
    int top = cy - h / 2;
    int lx = EYE_LX + (int)(lookX / 4);
    int rx = EYE_RX + (int)(lookX / 4);
    int slant = (18 * h) / EYE_H;
    drawEye(lx, top, EYE_W, h);
    drawEye(rx, top, EYE_W, h);
    display.fillTriangle(lx - 1, top - 1, lx + EYE_W + 1, top - 1, lx - 1, top + slant, SSD1306_BLACK);
    display.fillTriangle(rx - 1, top - 1, rx + EYE_W + 1, top - 1, rx + EYE_W + 1, top + slant, SSD1306_BLACK);
    int ty = (cy - EYE_H / 2) + EYE_H - 4 + (int)((now / 60) % 40);
    if (ty < 62) {
      int tx = lx + 8;
      display.fillCircle(tx, ty, 2, SSD1306_WHITE);
      display.fillTriangle(tx - 2, ty, tx + 2, ty, tx, ty - 5, SSD1306_WHITE);
    }
  }

  display.display();
}

void showInfo() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 2);
  display.print("Wi-Fi name");
  display.setCursor(0, 13);
  display.print(apName);
  display.setCursor(0, 28);
  display.print("Password");
  display.setCursor(0, 39);
  display.print(apPass);
  display.setCursor(0, 54);
  display.print("Open 192.168.4.1");
  display.display();
}

// A tap shows the next face for a few seconds, or leaves the photo.
void onTap() {
  if (screenOff) {
    turnScreenOn();
  } else if (infoUntil) {
    infoUntil = 0;
    if (imageMode) showSavedImage();
  } else if (imageMode) {
    if (!goToEyes()) Serial.println("Could not save robot eyes mode.");
  } else {
    static const Mood FACES[] = {MOOD_LOVE, MOOD_FUNNY, MOOD_FUNNY, MOOD_ANGRY, MOOD_SLEEPY, MOOD_SAD};
    mood = lastMood = FACES[tapFace];
    funnyStyle = tapFace == 2;
    tapFace = (tapFace + 1) % 6;
    tapUntil = moodEnd = millis() + 4000;
  }
}

void onHold() {
  if (screenOff) turnScreenOn();
  infoUntil = millis() + 30000;
  if (oledReady) showInfo();
}

void setupTouch() {
  touchCount = 0;
  for (uint8_t pin : FREE_PINS) {
    // 2, 8 and 9 have pull-ups on many boards, so they cannot be read as a touch output.
    if (pin == sdaPin || pin == sclPin || pin == 2 || pin == 8 || pin == 9) continue;
    pinMode(pin, INPUT_PULLDOWN);
    touchInputs[touchCount++] = {pin, false, 0};
  }
}

// The TTP223 output is low, and high while touched.
void checkTouch() {
  const unsigned long now = millis();
  bool pressed = false;
  for (uint8_t i = 0; i < touchCount; ++i) {
    TouchInput& t = touchInputs[i];
    if (touchPin >= 0 && t.pin != touchPin) continue;
    if (digitalRead(t.pin) == LOW) {
      t.wasLow = true;
      t.highSince = 0;
      continue;
    }
    if (!t.wasLow) continue;  // high since power-on: not a touch sensor
    if (!t.highSince) t.highSince = now ? now : 1;
    if (now - t.highSince < 40) continue;
    if (touchPin < 0) {
      touchPin = t.pin;
      Serial.printf("Touch sensor: GPIO%d\n", touchPin);
    }
    pressed = true;
  }
  if (standbyPending) return;
  if (pressed && !touching) {
    touchStart = now;
    holdDone = false;
  } else if (pressed && !holdDone && now - touchStart >= 1200) {
    holdDone = true;
    onHold();
  } else if (!pressed && touching && !holdDone) {
    onTap();
  }
  touching = pressed;
}

bool tryOled(int sda, int scl) {
  Wire.end();
  if (!Wire.begin(sda, scl, 400000)) return false;
  Wire.setTimeOut(10);
  for (uint8_t address : {0x3C, 0x3D}) {
    Wire.beginTransmission(address);
    if (Wire.endTransmission() != 0) continue;
    oledReady = display.begin(SSD1306_SWITCHCAPVCC, address, false, false);
    if (!oledReady) return false;
    sdaPin = sda;
    sclPin = scl;
    display.clearDisplay();
    display.setTextWrap(false);
    display.display();
    Serial.printf("OLED 0x%02X on SDA GPIO%d, SCL GPIO%d\n", address, sda, scl);
    return true;
  }
  return false;
}

void initOled() {
  if (tryOled(4, 5) || tryOled(8, 9)) return;
  Wire.end();
  // The pull-ups on the screen hold its two pins high, so only those pins are worth trying.
  uint8_t high[sizeof(FREE_PINS)], n = 0;
  for (uint8_t pin : FREE_PINS) {
    pinMode(pin, INPUT_PULLDOWN);
    delay(1);
    if (digitalRead(pin) == HIGH) high[n++] = pin;
  }
  for (uint8_t a = 0; a < n; ++a)
    for (uint8_t b = 0; b < n; ++b)
      if (a != b && tryOled(high[a], high[b])) return;
  Wire.end();
  Serial.println("OLED not found. Check SDA, SCL, VCC and GND.");
}

void startWifi() {
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
  char name[16], pass[9];
  snprintf(name, sizeof(name), "MOCHI-%02X%02X", mac[4], mac[5]);
  apName = name;
  WiFi.mode(WIFI_AP);
  if (storageReady) apPass = prefs.getString("pass", "");
  if (apPass.length() != 8) {
    snprintf(pass, sizeof(pass), "%08lu", (unsigned long)(esp_random() % 100000000UL));
    apPass = pass;
    if (storageReady) prefs.putString("pass", apPass);
  }
  if (!WiFi.softAP(apName, apPass)) Serial.println("Could not start Wi-Fi access point.");
  // Full power upsets the antenna of many SuperMini boards; this reaches further in practice.
  WiFi.setTxPower(WIFI_POWER_8_5dBm);
}

void setup() {
  Serial.begin(115200);
  Serial.printf("MOCHI %s\n", FW_VERSION);
  initOled();
  setupTouch();

  randomSeed(micros());
  storageReady = prefs.begin("mochi", false);
  if (storageReady) {
    imgAnim = prefs.getUChar("anim", 4);
    if (imgAnim > 4) imgAnim = 4;
    faceSel = prefs.getUChar("face", 0);
    if (faceSel > 7) faceSel = 0;
  } else {
    Serial.println("Could not open flash storage.");
  }

  unsigned long now = millis();
  nextBlink = now + 2000;
  nextLook = now + 1000;
  nextMoodAt = now + random(5000, 9000);
  nextImgAnim = now + ANIM_GAP;

  if (storageReady && prefs.getBool("img", false) &&
      prefs.getBytesLength("bmp") == sizeof(imgBuf) &&
      prefs.getBytes("bmp", imgBuf, sizeof(imgBuf)) == sizeof(imgBuf)) {
    imageMode = true;
    showSavedImage();
  }

  startWifi();
  Serial.printf("Phone page: http://%s\n", WiFi.softAPIP().toString().c_str());

  server.on("/", HTTP_GET, handleRoot);
  server.on("/upload", HTTP_POST, handleUpload);
  server.on("/eyes", HTTP_POST, handleEyes);
  server.on("/anim", HTTP_GET, handleAnim);
  server.on("/anim", HTTP_POST, handleAnim);
  server.on("/face", HTTP_GET, handleFace);
  server.on("/face", HTTP_POST, handleFace);
  server.on("/power", HTTP_POST, handlePower);
  server.begin();
}

void loop() {
  server.handleClient();
  checkTouch();

  unsigned long now = millis();

  if (standbyPending && reached(now, standbyAt) &&
      digitalRead(touchPin) == LOW) {
    goStandby();
  }

  if (!oledReady && reached(now, nextOledTry)) {
    // A loose wire at power-on: keep looking, so MOCHI wakes up when it is fixed.
    nextOledTry = now + 5000;
    initOled();
    setupTouch();
    if (oledReady && imageMode) showSavedImage();
  }
  if (screenOff || !oledReady) {
    delay(5);
    return;
  }
  if (infoUntil) {
    if (!reached(now, infoUntil)) {
      delay(5);
      return;
    }
    infoUntil = 0;
    if (imageMode) showSavedImage();
  }

  if (imageMode) {
    if (animActive) {
      if (now - lastFrame >= 25) {
        lastFrame = now;
        runImgAnim(now);
      }
    } else if (imgAnim != 0 && reached(now, nextImgAnim)) {
      startImgAnim(now);
    }
  } else if (now - lastFrame >= 30) {
    lastFrame = now;
    drawEyes();
  }
}