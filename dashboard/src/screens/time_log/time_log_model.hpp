#pragma once

// Qt-free core for the hands-on time log (#653): parse GET /time-log,
// keep empty days empty, and build the PUT payload Cross types himself.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/json/json_lite.hpp"

namespace rp::dashboard::time_log {

struct DayRecord {
  std::string date;
  bool recorded = false;
  std::optional<int64_t> hand_minutes;
  std::optional<int64_t> delegated_minutes;
  std::string note;
};

struct TimeLogReport {
  std::string disclaimer;
  DayRecord day;
  std::vector<DayRecord> days;
  int64_t recorded_days = 0;
  int64_t hand_minutes = 0;
  int64_t delegated_minutes = 0;
};

bool parse_day(const json_lite::Value& root, DayRecord& out);
bool parse_report(const json_lite::Value& root, TimeLogReport& out);

// Blank text stays empty. Explicit "0" is a recorded zero.
std::optional<int64_t> parse_minutes_field(const std::string& text);

json_lite::Value build_save_payload(const std::string& date, int64_t hand_minutes,
                                    int64_t delegated_minutes, const std::string& note);

std::string format_day_status(const DayRecord& day);

}  // namespace rp::dashboard::time_log
