#pragma once

// Qt-free port of Second-Mind `frontend/src/taskbar/ReminderStatus.tsx`.
// Parses GET /ca/reminders/status and formats the status-bar pill.

#include <optional>
#include <string>
#include <string_view>

namespace rp::dashboard {

struct ReminderUpcoming {
  std::string title;
  double fire_at = 0;
  std::string detail;
};

struct ReminderStatus {
  bool enabled = false;
  std::string intensity = "normal";
  std::string permission = "unknown";
  std::optional<double> last_checked_at;
  std::optional<std::string> last_error;
  std::optional<ReminderUpcoming> next;
  bool autostart = false;
};

struct ReminderStatusView {
  std::string label;
  std::string detail;
  std::string tone;  // "on", "off", "blocked"
};

bool parse_reminder_status(std::string_view json, ReminderStatus& out);
ReminderStatusView describe_reminder_status(const ReminderStatus& status);
std::string format_reminder_pill(const ReminderStatusView& view);
const char* reminder_pill_tone(const ReminderStatusView& view);

}  // namespace rp::dashboard
