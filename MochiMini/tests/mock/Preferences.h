#pragma once
#include "Arduino.h"
#include <map>
struct Preferences {
  std::map<std::string, std::string> v;
  bool begin(const char*, bool) { return true; }
  bool putBool(const char* k, bool x) { v[k] = x ? "1" : ""; return true; }
  bool getBool(const char* k, bool d) { return v.count(k) ? !v[k].empty() : d; }
  int putUChar(const char* k, int x) { v[k] = std::string(1, (char)x); return 1; }
  int getUChar(const char* k, int d) { return v.count(k) ? v[k][0] : d; }
  size_t putBytes(const char* k, const void* p, size_t n) { v[k] = std::string((const char*)p, n); return n; }
  size_t getBytesLength(const char* k) { return v[k].size(); }
  size_t getBytes(const char* k, void* p, size_t n) { memcpy(p, v[k].data(), n); return n; }
  size_t putString(const char* k, const String& s) { v[k] = s; return s.size(); }
  String getString(const char* k, const char* d) { return v.count(k) ? String(v[k].c_str()) : String(d); }
};
