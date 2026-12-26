#pragma once
#include "Arduino.h"
#include <map>
enum { HTTP_GET, HTTP_POST };
struct WebServer {
  WebServer(int) {}
  std::map<std::string, String> args;
  int method_ = HTTP_POST, code = 0;
  String arg(const char* n) { return args[n]; }
  int method() { return method_; }
  void send(int c, const char*, const String&) { code = c; }
  void send_P(int c, const char*, const char*) { code = c; }
  void on(const char*, int, void (*)()) {}
  void begin() {}
  void stop() {}
  void handleClient() {}
};
