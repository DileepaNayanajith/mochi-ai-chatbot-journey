#pragma once
// Reminders, countdowns and birthdays: pure date logic, no Arduino code, so it
// is covered by tests/planner.cpp. Times are UTC seconds; the local zone is a
// fixed offset (Sri Lanka has no daylight saving time).
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifndef TZ_OFFSET_MIN
#define TZ_OFFSET_MIN 330 // Asia/Colombo, UTC+5:30
#endif
#define MAX_PLANS 20
#define BIRTHDAY_HOUR 9            // birthday alert time, local
#define LATE_LIMIT_S (12 * 3600)   // still announce reminders missed while off
#define TIMER_LATE_LIMIT_S 600

enum PlanType : uint8_t { PLAN_NONE, PLAN_REMINDER, PLAN_TIMER, PLAN_BIRTHDAY };
enum Repeat : uint8_t { ONCE, DAILY, WEEKLY };

struct Plan {
  PlanType type = PLAN_NONE;
  uint8_t id = 0;
  Repeat repeat = ONCE;
  char text[64] = "";
  uint32_t due = 0;           // reminder/timer: UTC seconds
  uint8_t month = 0, day = 0; // birthday
  uint16_t firedYear = 0;     // birthday already announced in this year
};

struct Local {
  int year, month, day, hour, minute, second, weekday; // weekday 0 = Sunday
};

// Days since 1970-01-01 (Howard Hinnant's civil calendar algorithm).
inline int32_t daysFromCivil(int y, int m, int d) {
  y -= m <= 2;
  int era = (y >= 0 ? y : y - 399) / 400;
  int yoe = y - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}

inline Local toLocal(uint32_t utc) {
  int64_t t = int64_t(utc) + TZ_OFFSET_MIN * 60;
  int32_t days = int32_t(t / 86400), s = int32_t(t % 86400);
  int32_t z = days + 719468, era = z / 146097, doe = z - era * 146097;
  int32_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  int32_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
  Local l;
  l.day = doy - (153 * mp + 2) / 5 + 1;
  l.month = mp < 10 ? mp + 3 : mp - 9;
  l.year = yoe + era * 400 + (l.month <= 2);
  l.hour = s / 3600;
  l.minute = s / 60 % 60;
  l.second = s % 60;
  l.weekday = (days + 4) % 7;
  return l;
}

inline uint32_t toUtc(int y, int mo, int d, int h, int mi) {
  return uint32_t(int64_t(daysFromCivil(y, mo, d)) * 86400 + h * 3600 + mi * 60 - TZ_OFFSET_MIN * 60);
}

inline bool isLeap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }
inline int daysIn(int y, int m) {
  static const uint8_t D[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  return m < 1 || m > 12 ? 0 : D[m - 1] + (m == 2 && isLeap(y));
}

// "HH:MM" plus optional "YYYY-MM-DD" -> UTC. Without a date: the next time the
// clock shows HH:MM. Returns 0 when invalid or in the past.
inline uint32_t parseWhen(const char *time, const char *date, uint32_t now) {
  int h, m, y, mo, d;
  if (!time || sscanf(time, "%d:%d", &h, &m) != 2 || h < 0 || h > 23 || m < 0 || m > 59)
    return 0;
  if (date && *date) {
    if (sscanf(date, "%d-%d-%d", &y, &mo, &d) != 3 || y < 2024 || y > 2099 || d < 1 || d > daysIn(y, mo))
      return 0;
    uint32_t t = toUtc(y, mo, d, h, m);
    return t > now ? t : 0;
  }
  Local l = toLocal(now);
  uint32_t t = toUtc(l.year, l.month, l.day, h, m);
  return t > now ? t : t + 86400;
}

inline void setText(char (&out)[64], const char *s) { // never cuts a UTF-8 letter in half
  size_t n = strlen(s ? s : "");
  if (n > 60) {
    n = 60;
    while (n && (uint8_t(s[n]) & 0xC0) == 0x80)
      n--;
  }
  if (n)
    memcpy(out, s, n);
  out[n] = 0;
}

inline uint32_t birthdayAt(const Plan &p, int year) {
  int last = daysIn(year, p.month);
  return toUtc(year, p.month, p.day < last ? p.day : last, BIRTHDAY_HOUR, 0);
}

inline uint32_t nextDue(const Plan &p, uint32_t now) {
  if (p.type != PLAN_BIRTHDAY)
    return p.due;
  int y = toLocal(now).year;
  bool over = now >= birthdayAt(p, y) + (24 - BIRTHDAY_HOUR) * 3600u; // that day has ended
  return birthdayAt(p, p.firedYear >= y || over ? y + 1 : y);
}

// True when p must be announced now. Updates or clears p for its next use;
// plans that are far too late are skipped silently.
inline bool takeDue(Plan &p, uint32_t now) {
  if (p.type == PLAN_NONE || now < nextDue(p, now))
    return false;
  if (p.type == PLAN_BIRTHDAY) {
    p.firedYear = toLocal(now).year;
    return true;
  }
  uint32_t late = now - p.due;
  bool announce = late <= (p.type == PLAN_TIMER ? TIMER_LATE_LIMIT_S : LATE_LIMIT_S);
  if (p.repeat == ONCE)
    p.type = PLAN_NONE;
  else {
    uint32_t step = p.repeat == DAILY ? 86400 : 7 * 86400;
    p.due += (late / step + 1) * step;
  }
  return announce;
}

inline void describeWhen(uint32_t utc, char *out, size_t n) {
  static const char *W[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  Local l = toLocal(utc);
  snprintf(out, n, "%s %04d-%02d-%02d %02d:%02d", W[l.weekday], l.year, l.month, l.day, l.hour, l.minute);
}
