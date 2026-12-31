// Qt-free ctest for the hands-on time log core (#653).

#include <cstdlib>
#include <iostream>
#include <string>

#include "core/json/json_lite.hpp"
#include "screens/time_log/time_log_model.hpp"

using namespace rp::dashboard::time_log;

namespace {

void expect(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    std::exit(1);
  }
}

}  // namespace

int main() {
  const std::string empty_body = R"({
    "disclaimer": "Cross enters these minutes.",
    "day": {"date": "2026-12-30", "recorded": false},
    "days": [],
    "totals": {"recorded_days": 0, "hand_minutes": 0, "delegated_minutes": 0}
  })";
  rp::dashboard::json_lite::Value empty_root;
  expect(rp::dashboard::json_lite::parse(empty_body, empty_root), "parse empty body");
  TimeLogReport empty;
  expect(parse_report(empty_root, empty), "parse empty report");
  expect(!empty.day.recorded, "empty day stays unrecorded");
  expect(!empty.day.hand_minutes.has_value(), "empty day has no hand minutes");
  expect(!empty.day.delegated_minutes.has_value(), "empty day has no delegated minutes");
  expect(empty.days.empty(), "no recorded days");
  expect(format_day_status(empty.day) == "Empty day — no minutes recorded.", "empty status");

  const std::string recorded_body = R"({
    "day": {"date": "2026-12-30", "recorded": true, "hand_minutes": 90,
            "delegated_minutes": 40, "note": "sketches"},
    "days": [{"date": "2026-12-30", "recorded": true, "hand_minutes": 90,
              "delegated_minutes": 40, "note": "sketches"}],
    "totals": {"recorded_days": 1, "hand_minutes": 90, "delegated_minutes": 40}
  })";
  rp::dashboard::json_lite::Value recorded_root;
  expect(rp::dashboard::json_lite::parse(recorded_body, recorded_root), "parse recorded body");
  TimeLogReport recorded;
  expect(parse_report(recorded_root, recorded), "parse recorded report");
  expect(recorded.day.recorded && recorded.day.hand_minutes == 90, "hand minutes");
  expect(recorded.day.delegated_minutes == 40, "delegated minutes");
  expect(recorded.days.size() == 1 && recorded.recorded_days == 1, "recorded totals");
  expect(recorded.hand_minutes == 90 && recorded.delegated_minutes == 40, "summed minutes");

  expect(!parse_minutes_field("").has_value(), "blank field stays empty");
  expect(!parse_minutes_field("  ").has_value(), "whitespace stays empty");
  expect(parse_minutes_field("0") == 0, "explicit zero is kept");
  expect(parse_minutes_field("90") == 90, "typed minutes");
  expect(!parse_minutes_field("nope").has_value(), "reject non-numeric");

  const auto payload = build_save_payload("2026-12-30", 90, 40, "sketches");
  expect(payload.string_or("date") == "2026-12-30", "payload date");
  expect(payload.int_or("hand_minutes") == 90, "payload hand");
  expect(payload.int_or("delegated_minutes") == 40, "payload delegated");

  std::cout << "time_log_core_test OK\n";
  return 0;
}
