#include <iostream>
#include <string>

#include "screens/ca_schedule/planner_calendar.hpp"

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
  using namespace rp::dashboard::ca_schedule;
  std::string error;

  const std::string window_json =
      R"([{"node_id":"aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa","title":"Seminar",)"
      R"("node_type":"event","kind":"block","starts_at":100.0,"ends_at":200.0,)"
      R"("all_day":false,"tz":"UTC","status":null,"recurrence_id":)"
      R"("bbbbbbbb-bbbb-bbbb-bbbb-bbbbbbbbbbbb","occurrence_key":"2026-03-02T09:00:00",)"
      R"("outcome":"done"},{"node_id":"cccccccc-cccc-cccc-cccc-cccccccccccc","title":"Submit",)"
      R"("node_type":"task","kind":"deadline","starts_at":300.0,"ends_at":null,)"
      R"("all_day":false,"tz":"UTC","status":"todo","recurrence_id":null,)"
      R"("occurrence_key":null,"outcome":null}])";
  std::vector<CalendarEntry> entries;
  check(parse_calendar_window(window_json, entries, &error), "window parses: " + error);
  check(entries.size() == 2, "two entries");
  if (entries.size() == 2) {
    check(entries[0].title == "Seminar" && entries[0].kind == "block", "block");
    check(entries[0].occurrence_key == "2026-03-02T09:00:00", "key");
    check(entries[0].outcome == "done", "outcome");
    check(entries[1].kind == "deadline" && entries[1].status == "todo", "deadline");
    check(!entries[1].ends_at.has_value(), "no end");
  }
  check(count_occurrences(entries) == 1 && count_deadlines(entries) == 1, "counts");
  check(calendar_kind_label("block") == "Block", "label");

  const std::string path = calendar_path(1.0, 2.0);
  check(path.find("/ca/planner/calendar?from=") == 0, "path prefix");
  check(path.find("&to=") != std::string::npos, "path to");
  const std::string created = create_event_body("Stand-up", 1.0, 2.0, false, "UTC", 0.0);
  check(created.find("\"title\":\"Stand-up\"") != std::string::npos, "event title");
  check(set_recurrence_body("FREQ=DAILY", "schedule").find("FREQ=DAILY") != std::string::npos,
        "rrule");
  check(set_exception_body("2026-03-02T09:00:00", "cancelled", std::nullopt, std::nullopt)
                .find("\"kind\":\"cancelled\"") != std::string::npos,
        "exception");
  check(log_occurrence_body("k", "done", 3.0).find("\"outcome\":\"done\"") != std::string::npos,
        "log");
  check(!parse_calendar_window("{}", entries), "object is not a window");

  if (g_failures) {
    std::cerr << g_failures << " of " << g_checks << " checks failed\n";
    return 1;
  }
  std::cout << g_checks << " checks passed\n";
  return 0;
}
