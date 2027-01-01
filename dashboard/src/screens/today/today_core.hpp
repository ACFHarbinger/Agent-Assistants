#pragma once

// Qt-free core of the Today screen (SM-INTEGRATE). Parses GET /today and builds
// the four allowed write bodies: habit check-in, inbox capture, card grade,
// task status.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace rp::dashboard::today {

inline constexpr const char* kScreenId = "today";

struct HabitRow {
  std::string id;
  std::string title;
  bool done = false;
  std::string day;
  std::string outcome;
};

struct WeekDayRow {
  std::string day;
  std::vector<HabitRow> habits;
};

struct WeekState {
  std::string start;
  std::string end;
  std::vector<WeekDayRow> days;
};

struct HoursDayRow {
  std::string date;
  bool recorded = false;
  std::optional<int64_t> hand_minutes;
  std::optional<int64_t> delegated_minutes;
};

struct HoursWeek {
  std::string start;
  std::string end;
  std::vector<HoursDayRow> days;
  int64_t recorded_days = 0;
  int64_t hand_minutes = 0;
  int64_t delegated_minutes = 0;
};

struct TaskRow {
  std::string id;
  std::string title;
  std::string status;
  std::string kind;
};

struct CardRow {
  std::string id;
  std::string title;
  std::string front;
  std::string back;
  std::string anchor_slug;
  bool drill = false;
  std::string state;
};

struct TodayState {
  std::string day;
  std::string timezone;
  std::string day_start;
  std::vector<HabitRow> habits;
  WeekState week;
  HoursWeek hours;
  std::vector<TaskRow> inbox;
  std::vector<TaskRow> tasks;
  std::vector<CardRow> cards;
};

TodayState parse_today(const std::string& json_text, std::string* error = nullptr);

std::string habit_checkin_body(bool done);
std::string inbox_capture_body(const std::string& title, std::string* error = nullptr);
std::string task_status_body(const std::string& status, std::string* error = nullptr);

// Drill cards: solver "fail" forces Again (rating 1). Solver "pass" needs
// Hard (2), Good (3) or Easy (4). Regular cards take rating 1..4.
std::string card_grade_body(bool drill, const std::string& solver, int rating,
                            std::string* error = nullptr);

std::string habit_checkin_path(const std::string& habit_id);
std::string task_status_path(const std::string& task_id);
std::string card_grade_path(const std::string& card_id);

}  // namespace rp::dashboard::today
