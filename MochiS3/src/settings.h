#pragma once
// Wi-Fi and Gemini key kept on the board (NVS), so one public firmware image works for
// everyone. printpro3d.lk/flash sends them over USB; secrets.h is only the fallback.
//   setup                                     prints the current state, never the secrets
//   setup {"ssid":"..","pass":"..","gemini":".."}   saves the given fields and restarts
#include <ArduinoJson.h>
#include <Preferences.h>
#ifndef GEMINI_API_KEY
#define GEMINI_API_KEY ""
#endif

String homeSsid, homePass, geminiKey;

void settingsLoad() {
  Preferences p;
  bool saved = p.begin("setup", true);
  bool wifi = saved && p.isKey("ssid");
  homeSsid = wifi ? p.getString("ssid") : String(WIFI_NAME);
  homePass = wifi ? p.getString("pass") : String(WIFI_PASS);
  geminiKey = saved && p.isKey("gemini") ? p.getString("gemini") : String(GEMINI_API_KEY);
  if (saved)
    p.end();
}

void settingsReport(const char *error, bool saved) {
  JsonDocument d;
  d["fw"] = FW_VERSION;
  d["ssid"] = homeSsid;
  d["gemini"] = geminiKey.length() > 20;
  d["wifi"] = WiFi.status() == WL_CONNECTED;
  if (saved)
    d["saved"] = true;
  if (error)
    d["error"] = error;
  Serial.print("SETUP ");
  serializeJson(d, Serial);
  Serial.println();
}

// line: the whole command, not lower-cased. The secrets are never printed back.
void settingsCommand(const String &line) {
  String body = line.substring(5);
  body.trim();
  if (!body.length())
    return settingsReport(nullptr, false);
  JsonDocument d;
  if (deserializeJson(d, body))
    return settingsReport("format", false);
  String ssid = d["ssid"] | "", pass = d["pass"] | "", key = d["gemini"] | "";
  bool setWifi = !d["ssid"].isNull(), setKey = !d["gemini"].isNull();
  if (setWifi && (!ssid.length() || ssid.length() > 32))
    return settingsReport("ssid", false);
  if (setWifi && pass.length() && (pass.length() < 8 || pass.length() > 64))
    return settingsReport("pass", false);
  if (key.length() > 120)
    return settingsReport("gemini", false);
  Preferences p;
  bool ok = p.begin("setup", false);
  if (ok && setWifi) {
    ok = p.putString("ssid", ssid) == ssid.length();
    ok = p.putString("pass", pass) == pass.length() && ok;
  }
  if (ok && setKey)
    ok = p.putString("gemini", key) == key.length();
  p.end();
  settingsLoad();
  settingsReport(ok ? nullptr : "save", ok);
  if (ok) {
    Serial.flush();
    delay(300);
    ESP.restart();
  }
}
