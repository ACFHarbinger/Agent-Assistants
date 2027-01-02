#include "screens/today/today_core.hpp"

#include <iostream>
#include <string>

using namespace rp::dashboard::today;

namespace {

int g_checks = 0;
int g_failures = 0;

void check(bool cond, const std::string& label) {
  ++g_checks;
  if (!cond) {
    std::cerr << "FAIL: " << label << "\n";
    ++g_failures;
  }
}

}  // namespace

int main() {
  const std::string json = R"json({
    "day": "2026-12-30",
    "timezone": "Europe/Lisbon",
    "day_start": "04:00",
    "habits": [
      {"id": "sleep", "title": "Sleep", "done": false, "day": "2026-12-30"},
      {"id": "walk", "title": "Walk", "done": true, "day": "2026-12-30", "outcome": "done"},
      {"id": "outside", "title": "Time outside", "done": false, "day": "2026-12-30"},
      {"id": "exercise", "title": "Exercise", "done": false, "day": "2026-12-30"}
    ],
    "week": {
      "start": "2026-12-28",
      "end": "2027-01-03",
      "days": [
        {"day": "2026-12-28", "habits": []},
        {"day": "2026-12-29", "habits": []},
        {"day": "2026-12-30", "habits": [
          {"id": "walk", "title": "Walk", "done": true, "day": "2026-12-30", "outcome": "done"}
        ]},
        {"day": "2026-12-31", "habits": []},
        {"day": "2027-01-01", "habits": []},
        {"day": "2027-01-02", "habits": []},
        {"day": "2027-01-03", "habits": []}
      ]
    },
    "hours": {
      "start": "2026-12-27",
      "end": "2027-01-02",
      "days": [
        {"date": "2026-12-27", "recorded": false},
        {"date": "2026-12-28", "recorded": false},
        {"date": "2026-12-29", "recorded": false},
        {"date": "2026-12-30", "recorded": true, "hand_minutes": 90, "delegated_minutes": 40},
        {"date": "2026-12-31", "recorded": false},
        {"date": "2027-01-01", "recorded": false},
        {"date": "2027-01-02", "recorded": false}
      ],
      "totals": {"recorded_days": 1, "hand_minutes": 90, "delegated_minutes": 40}
    },
    "inbox": [{"id": "t1", "title": "Buy milk", "status": "todo", "kind": "task"}],
    "tasks": [{"id": "t2", "title": "Ship notes", "status": "in_progress", "kind": "task"}],
    "cards": [
      {"id": "c1", "title": "Attention", "front": "What is attention?", "back": "A filter.", "anchor_slug": "", "drill": false, "state": "new"},
      {"id": "c2", "title": "Lean drills", "front": "Prove A /\\ B.", "back": "Intro.", "anchor_slug": "and-intro", "drill": true, "state": "new"}
    ]
  })json";

  std::string error;
  const TodayState state = parse_today(json, &error);
  check(error.empty(), "parse succeeds");
  check(state.day == "2026-12-30", "day");
  check(state.timezone == "Europe/Lisbon", "timezone");
  check(state.day_start == "04:00", "day start 04:00");
  check(state.habits.size() == 4, "four habits");
  check(state.habits[1].id == "walk" && state.habits[1].done, "walk checked in");
  check(state.week.start == "2026-12-28" && state.week.end == "2027-01-03", "habit week bounds");
  check(state.week.days.size() == 7, "seven habit days");
  check(state.week.days[0].habits.empty(), "empty Monday stays empty");
  check(state.week.days[2].habits.size() == 1 && state.week.days[2].habits[0].id == "walk",
        "Wednesday lists only the logged walk");
  check(state.hours.start == "2026-12-27" && state.hours.end == "2027-01-02", "hours week bounds");
  check(state.hours.days.size() == 7, "seven hours days");
  check(!state.hours.days[0].recorded, "empty Sunday stays unrecorded");
  check(!state.hours.days[0].hand_minutes.has_value(), "empty Sunday has no hand minutes");
  check(!state.hours.days[0].delegated_minutes.has_value(), "empty Sunday has no delegated minutes");
  check(state.hours.days[3].recorded && state.hours.days[3].hand_minutes == 90 &&
            state.hours.days[3].delegated_minutes == 40,
        "Wednesday shows recorded minutes");
  check(state.hours.recorded_days == 1 && state.hours.hand_minutes == 90 &&
            state.hours.delegated_minutes == 40,
        "hours totals sum recorded days");
  check(state.inbox.size() == 1 && state.inbox[0].title == "Buy milk", "inbox row");
  check(state.tasks.size() == 1 && state.tasks[0].status == "in_progress", "task row");
  check(state.cards.size() == 2, "two cards");
  check(!state.cards[0].drill, "regular card");
  check(state.cards[1].drill && state.cards[1].anchor_slug == "and-intro", "drill card");

  check(habit_checkin_body(true) == R"({"done":true})", "habit check-in body");
  check(inbox_capture_body("  Buy milk  ") == R"({"title":"Buy milk"})", "inbox body");
  check(inbox_capture_body("   ", &error).empty(), "empty inbox refused");
  check(task_status_body("done") == R"({"status":"done"})", "task status body");
  check(card_grade_body(true, "fail", 4) == R"({"solver":"fail"})", "solver fail forces Again path");
  check(card_grade_body(true, "pass", 1, &error).empty(), "pass refuses Again");
  check(card_grade_body(true, "pass", 3) == R"({"solver":"pass","rating":3})", "pass Good");
  check(card_grade_body(false, "", 1) == R"({"rating":1})", "regular Again");
  check(habit_checkin_path("walk") == "/today/habits/walk/checkin", "habit path");
  check(task_status_path("abc") == "/today/tasks/abc/status", "task path");
  check(card_grade_path("abc") == "/today/cards/abc/grade", "card path");

  error.clear();
  const TodayState legacy = parse_today(
      R"json({"day":"2026-12-30","habits":[],"week":{"start":"2026-12-27","end":"2027-01-02","days":[]}})json",
      &error);
  check(error.empty(), "legacy today reply still parses");
  check(legacy.hours.days.empty(), "missing hours stays empty");

  std::cout << "today_core_tests: " << (g_checks - g_failures) << "/" << g_checks << " passed\n";
  return g_failures == 0 ? 0 : 1;
}
