#include "time_log_model.hpp"

#include <cctype>
#include <cstdlib>

namespace rp::dashboard::time_log {

namespace {

std::string trim(const std::string& text) {
  std::size_t begin = 0;
  while (begin < text.size() && std::isspace(static_cast<unsigned char>(text[begin]))) {
    ++begin;
  }
  std::size_t end = text.size();
  while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) {
    --end;
  }
  return text.substr(begin, end - begin);
}

}  // namespace

bool parse_day(const json_lite::Value& root, DayRecord& out) {
  if (!root.is_object()) return false;
  out = DayRecord{};
  out.date = root.string_or("date");
  out.recorded = root.bool_or("recorded", false);
  out.note = root.string_or("note");
  if (!out.recorded) {
    out.hand_minutes.reset();
    out.delegated_minutes.reset();
    out.note.clear();
    return !out.date.empty();
  }
  out.hand_minutes = root.opt_int("hand_minutes");
  out.delegated_minutes = root.opt_int("delegated_minutes");
  return !out.date.empty() && out.hand_minutes.has_value() && out.delegated_minutes.has_value();
}

bool parse_report(const json_lite::Value& root, TimeLogReport& out) {
  if (!root.is_object()) return false;
  out = TimeLogReport{};
  out.disclaimer = root.string_or("disclaimer");
  if (const auto* day = root.find("day")) {
    if (!parse_day(*day, out.day)) return false;
  }
  if (const auto* days = root.find("days")) {
    if (!days->is_array()) return false;
    for (const auto& row : days->arr_val) {
      DayRecord parsed;
      if (!parse_day(row, parsed) || !parsed.recorded) return false;
      out.days.push_back(parsed);
    }
  }
  if (const auto* totals = root.find("totals")) {
    if (!totals->is_object()) return false;
    out.recorded_days = totals->int_or("recorded_days");
    out.hand_minutes = totals->int_or("hand_minutes");
    out.delegated_minutes = totals->int_or("delegated_minutes");
  }
  return true;
}

std::optional<int64_t> parse_minutes_field(const std::string& text) {
  const std::string value = trim(text);
  if (value.empty()) return std::nullopt;
  char* end = nullptr;
  const long parsed = std::strtol(value.c_str(), &end, 10);
  if (end == value.c_str() || *end != '\0') return std::nullopt;
  if (parsed < 0 || parsed > 24 * 60) return std::nullopt;
  return static_cast<int64_t>(parsed);
}

json_lite::Value build_save_payload(const std::string& date, int64_t hand_minutes,
                                    int64_t delegated_minutes, const std::string& note) {
  return json_lite::Value::object({
      {"date", json_lite::Value::string(date)},
      {"hand_minutes", json_lite::Value::integer(hand_minutes)},
      {"delegated_minutes", json_lite::Value::integer(delegated_minutes)},
      {"note", json_lite::Value::string(note)},
  });
}

std::string format_day_status(const DayRecord& day) {
  if (!day.recorded) return "Empty day — no minutes recorded.";
  return "Recorded: " + std::to_string(*day.hand_minutes) + " hand · " +
         std::to_string(*day.delegated_minutes) + " delegated.";
}

}  // namespace rp::dashboard::time_log
