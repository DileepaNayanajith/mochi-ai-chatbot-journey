#pragma once
// Stores reminders, countdowns and birthdays in flash and exposes them to both
// AIs as tools. Everything here runs on the main loop. Included by main.cpp.
#include "planner.h"

struct ToolParam {
  const char *name, *type, *desc;
  bool required;
};
struct PlanTool {
  const char *name, *desc;
  ToolParam params[5];
};

static const PlanTool PLAN_TOOLS[] = {
    {"set_reminder",
     "Set a reminder or alarm. Mochi rings and says it when it is due. Give minutes_from_now for "
     "relative times (one minute = 1), otherwise time (and date if a day was named; call get_time first to work out "
     "the date). Confirm the time returned in the result.",
     {{"text", "string", "What to remind about, short, in the user's own language", true},
      {"minutes_from_now", "integer", "Minutes from now", false},
      {"time", "string", "Local 24-hour time HH:MM", false},
      {"date", "string", "Local date YYYY-MM-DD", false},
      {"repeat", "string", "once, daily or weekly", false}}},
    {"start_countdown",
     "Start a countdown timer. The remaining time is shown on Mochi's screen and it rings at zero.",
     {{"minutes", "integer", "Minutes", false},
      {"seconds", "integer", "Seconds, added to minutes", false},
      {"label", "string", "What the timer is for, short", false}}},
    {"add_birthday",
     "Save a birthday. Mochi announces it every year on that day.",
     {{"name", "string", "Whose birthday", true},
      {"month", "integer", "1-12", true},
      {"day", "integer", "1-31", true}}},
    {"list_plans", "List all saved reminders, countdowns and birthdays with their ids.", {}},
    {"cancel_plan",
     "Delete one reminder, countdown or birthday. Use list_plans first to find its id.",
     {{"id", "integer", "The id from list_plans", true}}},
    {"focus_timer",
     "Focus timer for studying or working: Mochi stays quiet, then calls each break and each new round. Use it when the "
     "person wants to study, focus or do a pomodoro.",
     {{"action", "string", "start, stop or status", true},
      {"minutes", "integer", "Study minutes per round, 25 if not said", false},
      {"break_minutes", "integer", "Break minutes, 5 if not said", false},
      {"rounds", "integer", "Study rounds, 4 if not said", false}}},
    {"dance",
     "Dance mode: Mochi moves its head and eyes to the beat of music playing nearby. Call it when the person asks Mochi "
     "to dance, or to stop dancing.",
     {{"action", "string", "start or stop", true}}},
    {"get_time", "Get the current local date, weekday and time.", {}},
};

String focusTool(JsonVariantConst a);
String danceTool(JsonVariantConst a);
void focusSkip();
uint32_t focusEnd = 0; // UTC, 0 = no focus timer

Plan plans[MAX_PLANS];

uint32_t utcNow() {
  time_t t = time(nullptr);
  return t < 1700000000 ? 0 : uint32_t(t); // 0 = clock not set yet
}

void plansShow() { // countdown on the screen
  uint32_t end = focusEnd;
  for (auto &p : plans)
    if (p.type == PLAN_TIMER && (!end || p.due < end))
      end = p.due;
  faceCountdown(end);
}

void plansSave() {
  JsonDocument d;
  auto a = d.to<JsonArray>();
  for (auto &p : plans) {
    if (p.type == PLAN_NONE)
      continue;
    auto o = a.add<JsonArray>();
    o.add(p.id);
    o.add(int(p.type));
    o.add(int(p.repeat));
    o.add(p.text);
    o.add(p.due);
    o.add(p.month);
    o.add(p.day);
    o.add(p.firedYear);
  }
  String s;
  serializeJson(d, s);
  Preferences n;
  n.begin("mochi", false);
  if (!n.putBytes("plans", s.c_str(), s.length()))
    Serial.println("PLANS: could not save");
  n.end();
  plansShow();
}

void plansLoad() {
  Preferences n;
  n.begin("mochi", true);
  size_t len = n.isKey("plans") ? n.getBytesLength("plans") : 0;
  std::vector<char> b(len + 1);
  if (len)
    n.getBytes("plans", b.data(), len);
  n.end();
  JsonDocument d;
  if (len && !deserializeJson(d, (const char *)b.data(), len)) {
    int i = 0;
    for (JsonArray o : d.as<JsonArray>()) {
      if (i >= MAX_PLANS)
        break;
      Plan &p = plans[i++];
      p.id = o[0];
      p.type = PlanType(o[1].as<int>());
      p.repeat = Repeat(o[2].as<int>());
      setText(p.text, o[3] | "");
      p.due = o[4];
      p.month = o[5];
      p.day = o[6];
      p.firedYear = o[7];
    }
    Serial.printf("PLANS: %d loaded\n", i);
  }
  plansShow();
}

Plan *planNew(PlanType type, const char *text) {
  Plan *slot = nullptr;
  uint8_t id = 1;
  for (bool used = true; used; id += used) {
    used = false;
    for (auto &p : plans)
      used |= p.type != PLAN_NONE && p.id == id;
  }
  for (auto &p : plans)
    if (p.type == PLAN_NONE && !slot)
      slot = &p;
  if (!slot)
    return nullptr;
  *slot = Plan();
  slot->type = type;
  slot->id = id;
  setText(slot->text, text);
  return slot;
}

String planLine(const Plan &p, uint32_t now) {
  static const char *K[] = {"", "reminder", "countdown", "birthday"};
  char when[40], b[180];
  if (p.type == PLAN_TIMER) {
    uint32_t left = p.due > now ? p.due - now : 0;
    snprintf(when, sizeof(when), "%u min %u s left", (unsigned)(left / 60), (unsigned)(left % 60));
  } else
    describeWhen(nextDue(p, now), when, sizeof(when));
  snprintf(b, sizeof(b), "id %d: %s \"%s\", %s%s", p.id, K[p.type], p.text, when,
           p.repeat == DAILY ? ", daily" : p.repeat == WEEKLY ? ", weekly" : "");
  return b;
}

bool isPlanTool(const char *name) {
  for (auto &t : PLAN_TOOLS)
    if (!strcmp(t.name, name))
      return true;
  return false;
}

// Runs one tool. The returned text goes back to the AI.
String planTool(const String &name, JsonVariantConst a) {
  if (name == "focus_timer")
    return focusTool(a);
  if (name == "dance")
    return danceTool(a);
  uint32_t now = utcNow();
  if (!now)
    return "error: the clock is not set yet, try again in a minute";
  Plan *p = nullptr;
  if (name == "get_time") {
    char b[40];
    describeWhen(now, b, sizeof(b));
    return String("Local time: ") + b;
  }
  if (name == "list_plans") {
    String s;
    for (auto &q : plans)
      if (q.type != PLAN_NONE)
        s += planLine(q, now) + "\n";
    return s.length() ? s : String("Nothing is saved.");
  }
  if (name == "cancel_plan") {
    int id = a["id"].as<int>();
    for (auto &q : plans)
      if (q.type != PLAN_NONE && q.id == id) {
        String s = "Deleted " + planLine(q, now);
        q = Plan();
        plansSave();
        return s;
      }
    return "error: no plan has that id";
  }
  if (name == "start_countdown") {
    long s = a["minutes"].as<long>() * 60 + a["seconds"].as<long>();
    if (s < 1 || s > 86400)
      return "error: the countdown must be between 1 second and 24 hours";
    if ((p = planNew(PLAN_TIMER, a["label"] | "")))
      p->due = now + s;
  } else if (name == "add_birthday") {
    int m = a["month"].as<int>(), d = a["day"].as<int>();
    if (d < 1 || d > daysIn(2024, m) || !strlen(a["name"] | ""))
      return "error: need a name and a valid month and day";
    if ((p = planNew(PLAN_BIRTHDAY, a["name"] | ""))) {
      p->month = m;
      p->day = d;
    }
  } else if (name == "set_reminder") {
    String r = a["repeat"] | "once";
    long mins = a["minutes_from_now"].as<long>();
    uint32_t due = mins > 0 && mins <= 527040 ? now + mins * 60
                                              : parseWhen(a["time"] | "", a["date"] | "", now);
    if (!due)
      return "error: missing, invalid or past time. Use minutes_from_now, or time HH:MM with an "
             "optional date YYYY-MM-DD in the future";
    if ((p = planNew(PLAN_REMINDER, a["text"] | "reminder"))) {
      p->due = due;
      p->repeat = r == "daily" ? DAILY : r == "weekly" ? WEEKLY : ONCE;
    }
  } else
    return "error: unknown tool";
  if (!p)
    return "error: the list is full (20), delete something first";
  plansSave();
  String s = "Saved " + planLine(*p, now);
  if (p->type == PLAN_REMINDER) { // lets the AI notice a misheard time
    uint32_t m = (p->due - now + 30) / 60;
    s += " (in " + String(m / 60) + " h " + String(m % 60) + " min). If that is not what the person asked for, cancel it and ask again.";
  }
  return s;
}

// Adds the tool list in MCP (XiaoZhi) or Gemini format.
void addPlanTools(JsonArray out, bool forGemini) {
  for (auto &t : PLAN_TOOLS) {
    auto o = out.add<JsonObject>();
    o["name"] = forGemini ? String(t.name) : String("self.planner.") + t.name;
    o["description"] = t.desc;
    if (forGemini && !t.params[0].name)
      continue; // Gemini rejects empty parameter objects
    auto s = o[forGemini ? "parameters" : "inputSchema"].to<JsonObject>();
    s["type"] = forGemini ? "OBJECT" : "object";
    auto props = s["properties"].to<JsonObject>();
    for (auto &q : t.params) {
      if (!q.name)
        break;
      String type = q.type;
      if (forGemini)
        type.toUpperCase();
      props[q.name]["type"] = type;
      props[q.name]["description"] = q.desc;
      if (q.required)
        s["required"].add(q.name);
    }
  }
}
