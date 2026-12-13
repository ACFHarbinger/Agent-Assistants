#include <iostream>
#include <string>

#include "core/reminder_status.hpp"

using namespace rp::dashboard;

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
  ReminderStatus st;
  check(parse_reminder_status(
            R"({"enabled":true,"intensity":"normal","permission":"granted","last_checked_at":1800000000,"last_error":null,"next":{"title":"Standup","fire_at":1800000600,"detail":"Starts at 09:00"},"autostart":false})",
            st),
        "parse on status");
  check(st.enabled && st.intensity == "normal" && st.permission == "granted", "fields");
  check(st.next.has_value() && st.next->title == "Standup", "next title");
  auto on = describe_reminder_status(st);
  check(on.tone == "on" && on.label == "Reminders on", "on label");
  check(on.detail.find("Standup") != std::string::npos, "names the next one");
  check(std::string(reminder_pill_tone(on)) == "ok", "on tone");

  st.enabled = false;
  st.next.reset();
  auto off = describe_reminder_status(st);
  check(off.tone == "off" && off.label == "Reminders off", "off label");

  st.enabled = true;
  st.permission = "denied";
  auto blocked = describe_reminder_status(st);
  check(blocked.tone == "blocked" && blocked.label == "Reminders blocked", "denied is blocked");

  st.permission = "granted";
  st.last_error = std::string("The notification could not be shown: no service");
  auto err = describe_reminder_status(st);
  check(err.detail == "The notification could not be shown: no service", "last_error wins");
  check(format_reminder_pill(err) == "Reminders blocked", "pill text");

  if (g_failures != 0) {
    std::cerr << g_failures << " of " << g_checks << " checks failed\n";
    return 1;
  }
  std::cout << g_checks << " checks passed\n";
  return 0;
}
