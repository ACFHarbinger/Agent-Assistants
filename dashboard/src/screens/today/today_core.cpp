#include "today_core.hpp"

#include "core/json/json_lite.hpp"

namespace rp::dashboard::today {

namespace {

using json_lite::Value;

std::string get_str(const Value& obj, std::string_view key, const std::string& fallback = "") {
  if (!obj.is_object()) return fallback;
  const Value* v = obj.find(key);
  return (v && v->is_string()) ? v->str_val : fallback;
}

bool get_bool(const Value& obj, std::string_view key, bool fallback = false) {
  if (!obj.is_object()) return fallback;
  const Value* v = obj.find(key);
  return (v && v->is_bool()) ? v->bool_val : fallback;
}

std::string json_escape(const std::string& in) {
  std::string out;
  out.reserve(in.size() + 8);
  for (unsigned char c : in) {
    switch (c) {
      case '"':
        out += "\\\"";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        out += static_cast<char>(c);
        break;
    }
  }
  return out;
}

TaskRow parse_task(const Value& v) {
  TaskRow row;
  row.id = get_str(v, "id");
  row.title = get_str(v, "title");
  row.status = get_str(v, "status");
  row.kind = get_str(v, "kind");
  return row;
}

HabitRow parse_habit(const Value& v) {
  HabitRow row;
  row.id = get_str(v, "id");
  row.title = get_str(v, "title");
  row.done = get_bool(v, "done");
  row.day = get_str(v, "day");
  row.outcome = get_str(v, "outcome");
  return row;
}

HoursDayRow parse_hours_day(const Value& v) {
  HoursDayRow row;
  row.date = get_str(v, "date");
  if (row.date.empty()) row.date = get_str(v, "day");
  row.recorded = get_bool(v, "recorded");
  if (!row.recorded) return row;
  row.hand_minutes = v.opt_int("hand_minutes");
  row.delegated_minutes = v.opt_int("delegated_minutes");
  return row;
}

}  // namespace

TodayState parse_today(const std::string& json_text, std::string* error) {
  TodayState state;
  Value root;
  if (!json_lite::parse(json_text, root) || !root.is_object()) {
    if (error) *error = "today reply is not an object";
    return state;
  }
  state.day = get_str(root, "day");
  state.timezone = get_str(root, "timezone");
  state.day_start = get_str(root, "day_start");
  if (const Value* habits = root.find("habits"); habits && habits->is_array()) {
    for (const Value& v : habits->arr_val) {
      if (!v.is_object()) continue;
      state.habits.push_back(parse_habit(v));
    }
  }
  if (const Value* week = root.find("week"); week && week->is_object()) {
    state.week.start = get_str(*week, "start");
    state.week.end = get_str(*week, "end");
    if (const Value* days = week->find("days"); days && days->is_array()) {
      for (const Value& day_val : days->arr_val) {
        if (!day_val.is_object()) continue;
        WeekDayRow day;
        day.day = get_str(day_val, "day");
        if (const Value* logged = day_val.find("habits"); logged && logged->is_array()) {
          for (const Value& habit_val : logged->arr_val) {
            if (!habit_val.is_object()) continue;
            day.habits.push_back(parse_habit(habit_val));
          }
        }
        state.week.days.push_back(std::move(day));
      }
    }
  }
  if (const Value* hours = root.find("hours"); hours && hours->is_object()) {
    state.hours.start = get_str(*hours, "start");
    state.hours.end = get_str(*hours, "end");
    if (const Value* days = hours->find("days"); days && days->is_array()) {
      for (const Value& day_val : days->arr_val) {
        if (!day_val.is_object()) continue;
        state.hours.days.push_back(parse_hours_day(day_val));
      }
    }
    if (const Value* totals = hours->find("totals"); totals && totals->is_object()) {
      state.hours.recorded_days = totals->int_or("recorded_days");
      state.hours.hand_minutes = totals->int_or("hand_minutes");
      state.hours.delegated_minutes = totals->int_or("delegated_minutes");
    }
  }
  auto read_tasks = [](const Value& root, const char* key, std::vector<TaskRow>& out) {
    if (const Value* arr = root.find(key); arr && arr->is_array()) {
      for (const Value& v : arr->arr_val) {
        if (!v.is_object()) continue;
        out.push_back(parse_task(v));
      }
    }
  };
  read_tasks(root, "inbox", state.inbox);
  read_tasks(root, "tasks", state.tasks);
  if (const Value* cards = root.find("cards"); cards && cards->is_array()) {
    for (const Value& v : cards->arr_val) {
      if (!v.is_object()) continue;
      CardRow row;
      row.id = get_str(v, "id");
      row.title = get_str(v, "title");
      row.front = get_str(v, "front");
      row.back = get_str(v, "back");
      row.anchor_slug = get_str(v, "anchor_slug");
      row.drill = get_bool(v, "drill") || !row.anchor_slug.empty();
      row.state = get_str(v, "state");
      state.cards.push_back(std::move(row));
    }
  }
  return state;
}

std::string habit_checkin_body(bool done) {
  return done ? R"({"done":true})" : R"({"done":false})";
}

std::string inbox_capture_body(const std::string& title, std::string* error) {
  std::string trimmed = title;
  const auto b = trimmed.find_first_not_of(" \t\r\n");
  if (b == std::string::npos) {
    if (error) *error = "title is empty";
    return {};
  }
  const auto e = trimmed.find_last_not_of(" \t\r\n");
  trimmed = trimmed.substr(b, e - b + 1);
  return std::string("{\"title\":\"") + json_escape(trimmed) + "\"}";
}

std::string task_status_body(const std::string& status, std::string* error) {
  if (status != "todo" && status != "in_progress" && status != "paused" && status != "done" &&
      status != "dropped") {
    if (error) *error = "unknown status";
    return {};
  }
  return std::string("{\"status\":\"") + status + "\"}";
}

std::string card_grade_body(bool drill, const std::string& solver, int rating, std::string* error) {
  if (drill) {
    if (solver == "fail") {
      return R"({"solver":"fail"})";
    }
    if (solver != "pass") {
      if (error) *error = "a drill grade needs solver fail or pass";
      return {};
    }
    if (rating != 2 && rating != 3 && rating != 4) {
      if (error) *error = "a passed drill needs Hard, Good or Easy";
      return {};
    }
    return std::string("{\"solver\":\"pass\",\"rating\":") + std::to_string(rating) + "}";
  }
  if (rating < 1 || rating > 4) {
    if (error) *error = "rating must be 1, 2, 3 or 4";
    return {};
  }
  return std::string("{\"rating\":") + std::to_string(rating) + "}";
}

std::string habit_checkin_path(const std::string& habit_id) {
  return "/today/habits/" + habit_id + "/checkin";
}

std::string task_status_path(const std::string& task_id) {
  return "/today/tasks/" + task_id + "/status";
}

std::string card_grade_path(const std::string& card_id) {
  return "/today/cards/" + card_id + "/grade";
}

}  // namespace rp::dashboard::today
