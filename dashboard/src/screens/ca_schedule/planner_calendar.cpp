#include "planner_calendar.hpp"

#include "screens/ca_tasks/ca_reply.hpp"

namespace rp::dashboard::ca_schedule {

using json_util::JsonObject;
using json_util::JsonValue;
using namespace rp::dashboard::ca_work;

namespace {

bool parse_root(const std::string& body, JsonValue& out, std::string* error) {
  std::string why;
  if (!json_util::json_parse(body, out, &why)) {
    if (error) *error = "reply is not JSON: " + why;
    return false;
  }
  return true;
}

JsonValue num_or_null(const std::optional<double>& value) {
  return value ? JsonValue(*value) : JsonValue(nullptr);
}

}  // namespace

bool parse_calendar_entry(const JsonValue& value, CalendarEntry& out) {
  if (!value.is_object()) return false;
  out = CalendarEntry{};
  out.node_id = str_field(value, "node_id");
  if (out.node_id.empty()) return false;
  out.title = str_field(value, "title");
  out.node_type = str_field(value, "node_type");
  out.kind = str_field(value, "kind");
  out.starts_at = opt_num_field(value, "starts_at").value_or(0);
  out.ends_at = opt_num_field(value, "ends_at");
  out.all_day = bool_field(value, "all_day");
  out.tz = str_field(value, "tz");
  out.status = str_field(value, "status");
  out.recurrence_id = str_field(value, "recurrence_id");
  out.occurrence_key = str_field(value, "occurrence_key");
  out.outcome = str_field(value, "outcome");
  return true;
}

bool parse_calendar_window(const std::string& body, std::vector<CalendarEntry>& out,
                           std::string* error) {
  out.clear();
  JsonValue root;
  if (!parse_root(body, root, error)) return false;
  if (!root.is_array()) {
    if (error) *error = "reply is not a calendar window";
    return false;
  }
  for (const auto& item : *root.as_array()) {
    CalendarEntry parsed;
    if (parse_calendar_entry(item, parsed)) out.push_back(std::move(parsed));
  }
  return true;
}

std::string calendar_path(double from, double to) {
  return "/ca/planner/calendar?from=" + json_util::json_stringify(JsonValue(from)) +
         "&to=" + json_util::json_stringify(JsonValue(to));
}

std::string create_event_body(const std::string& title, double starts_at, double ends_at,
                              bool all_day, const std::string& tz, double now) {
  JsonObject schedule{{"starts_at", JsonValue(starts_at)},
                      {"ends_at", JsonValue(ends_at)},
                      {"due_at", JsonValue(nullptr)},
                      {"all_day", JsonValue(all_day)},
                      {"tz", JsonValue(tz)}};
  return json_util::json_stringify(JsonValue(JsonObject{
      {"title", JsonValue(title)},
      {"schedule", JsonValue(std::move(schedule))},
      {"now", JsonValue(now)},
  }));
}

std::string set_recurrence_body(const std::string& rrule, const std::string& mode) {
  return json_util::json_stringify(
      JsonValue(JsonObject{{"rrule", JsonValue(rrule)}, {"mode", JsonValue(mode)}}));
}

std::string set_exception_body(const std::string& occurrence_key, const std::string& kind,
                               const std::optional<double>& starts_at,
                               const std::optional<double>& ends_at) {
  return json_util::json_stringify(JsonValue(JsonObject{
      {"occurrence_key", JsonValue(occurrence_key)},
      {"kind", JsonValue(kind)},
      {"starts_at", num_or_null(starts_at)},
      {"ends_at", num_or_null(ends_at)},
  }));
}

std::string log_occurrence_body(const std::string& occurrence_key, const std::string& outcome,
                                double at) {
  return json_util::json_stringify(JsonValue(JsonObject{
      {"occurrence_key", JsonValue(occurrence_key)},
      {"outcome", JsonValue(outcome)},
      {"now", JsonValue(at)},
  }));
}

std::string calendar_kind_label(const std::string& kind) {
  if (kind == "block") return "Block";
  if (kind == "deadline") return "Deadline";
  return kind;
}

int count_occurrences(const std::vector<CalendarEntry>& entries) {
  int n = 0;
  for (const auto& entry : entries) {
    if (!entry.recurrence_id.empty()) ++n;
  }
  return n;
}

int count_deadlines(const std::vector<CalendarEntry>& entries) {
  int n = 0;
  for (const auto& entry : entries) {
    if (entry.kind == "deadline") ++n;
  }
  return n;
}

}  // namespace rp::dashboard::ca_schedule
