#pragma once

// Qt-free client of /ca/planner/calendar and /ca/planner/events. Wired into the
// ca-schedule screen so Second-Mind calendar occurrences sit beside scheduled goals.

#include <optional>
#include <string>
#include <vector>

#include "core/json/json_util.hpp"

namespace rp::dashboard::ca_schedule {

struct CalendarEntry {
  std::string node_id;
  std::string title;
  std::string node_type;
  std::string kind;  // "block" or "deadline"
  double starts_at = 0;
  std::optional<double> ends_at;
  bool all_day = false;
  std::string tz;
  std::string status;  // empty when the node has no status (events)
  std::string recurrence_id;
  std::string occurrence_key;
  std::string outcome;
};

bool parse_calendar_window(const std::string& body, std::vector<CalendarEntry>& out,
                           std::string* error = nullptr);
bool parse_calendar_entry(const json_util::JsonValue& value, CalendarEntry& out);

std::string calendar_path(double from, double to);
std::string create_event_body(const std::string& title, double starts_at, double ends_at,
                              bool all_day, const std::string& tz, double now);
std::string set_recurrence_body(const std::string& rrule, const std::string& mode);
std::string set_exception_body(const std::string& occurrence_key, const std::string& kind,
                               const std::optional<double>& starts_at,
                               const std::optional<double>& ends_at);
std::string log_occurrence_body(const std::string& occurrence_key, const std::string& outcome,
                                double at);

std::string calendar_kind_label(const std::string& kind);
int count_occurrences(const std::vector<CalendarEntry>& entries);
int count_deadlines(const std::vector<CalendarEntry>& entries);

}  // namespace rp::dashboard::ca_schedule
