// Host test: c++ -std=c++11 tests/planner.cpp -o /tmp/planner-test && /tmp/planner-test
#include "../src/planner.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <ctime>

int main() {
  // Calendar round trip against libc, every ~7 hours for 2024-2060.
  setenv("TZ", "UTC-5:30", 1);
  tzset();
  for (int64_t t = 1704067200; t < 2840140800LL; t += 25003) {
    time_t tt = t;
    struct tm *m = localtime(&tt);
    Local l = toLocal(uint32_t(t));
    assert(l.year == m->tm_year + 1900 && l.month == m->tm_mon + 1 && l.day == m->tm_mday);
    assert(l.hour == m->tm_hour && l.minute == m->tm_min && l.weekday == m->tm_wday);
    assert(toUtc(l.year, l.month, l.day, l.hour, l.minute) + l.second == uint32_t(t));
  }
  uint32_t now = toUtc(2026, 12, 21, 21, 30);
  // Next occurrence: later today, or tomorrow.
  assert(parseWhen("22:00", "", now) == now + 1800);
  assert(parseWhen("08:00", nullptr, now) == toUtc(2026, 12, 22, 8, 0));
  assert(parseWhen("21:30", "", now) == now + 86400);
  assert(parseWhen("07:15", "2027-01-01", now) == toUtc(2027, 1, 1, 7, 15));
  assert(!parseWhen("08:00", "2026-12-01", now) && !parseWhen("25:00", "", now));
  assert(!parseWhen("08:00", "2027-02-30", now) && !parseWhen("soon", "", now) && !parseWhen(nullptr, "", now));

  Plan p;
  p.type = PLAN_REMINDER;
  p.due = now + 60;
  assert(!takeDue(p, now) && takeDue(p, now + 60) && p.type == PLAN_NONE);
  // Daily and weekly move on, also after days without power.
  p.type = PLAN_REMINDER;
  p.repeat = DAILY;
  p.due = now;
  assert(takeDue(p, now + 5) && p.due == now + 86400);
  p.due = now;
  assert(!takeDue(p, now + 2 * 86400 + 50000) && p.due == now + 3 * 86400);
  p.repeat = WEEKLY;
  p.due = now;
  assert(takeDue(p, now) && p.due == now + 7 * 86400);
  // Too-late items are dropped silently.
  p.repeat = ONCE;
  p.due = now;
  assert(!takeDue(p, now + LATE_LIMIT_S + 1) && p.type == PLAN_NONE);
  p.type = PLAN_TIMER;
  p.due = now;
  assert(!takeDue(p, now + 3600) && p.type == PLAN_NONE);

  // Birthdays: once a year at 09:00, also when switched on later that day.
  Plan b;
  b.type = PLAN_BIRTHDAY;
  b.month = 12;
  b.day = 25;
  assert(nextDue(b, now) == toUtc(2026, 12, 25, 9, 0));
  assert(!takeDue(b, toUtc(2026, 12, 25, 8, 59)) && takeDue(b, toUtc(2026, 12, 25, 18, 0)));
  assert(!takeDue(b, toUtc(2026, 12, 25, 19, 0)) && nextDue(b, now) == toUtc(2027, 12, 25, 9, 0));
  b.firedYear = 0;
  assert(!takeDue(b, toUtc(2026, 12, 26, 0, 1)));
  assert(takeDue(b, toUtc(2027, 12, 25, 9, 0)));
  b.month = 2;
  b.day = 29;
  b.firedYear = 0;
  assert(nextDue(b, toUtc(2027, 1, 1, 0, 0)) == toUtc(2027, 2, 28, 9, 0));
  assert(nextDue(b, toUtc(2028, 1, 1, 0, 0)) == toUtc(2028, 2, 29, 9, 0));

  char t[64];
  setText(t, "තේ බොන්න තේ බොන්න තේ බොන්න තේ බොන්න");
  assert(strlen(t) <= 60 && strlen(t) % 1 == 0 && (uint8_t(t[strlen(t) - 1]) & 0x80));
  setText(t, nullptr);
  assert(!*t);
  puts("planner tests passed");
}
