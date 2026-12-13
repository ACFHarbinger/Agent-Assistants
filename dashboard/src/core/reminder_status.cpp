#include "core/reminder_status.hpp"

#include "core/json/json_lite.hpp"

namespace rp::dashboard {

namespace {

using rp::dashboard::json_lite::Value;

std::optional<double> opt_number(const Value& obj, std::string_view key) {
  const Value* v = obj.find(key);
  if (v == nullptr || v->is_null() || !v->is_number()) return std::nullopt;
  return v->type == Value::Type::Int ? static_cast<double>(v->int_val) : v->double_val;
}

std::optional<std::string> opt_string(const Value& obj, std::string_view key) {
  const Value* v = obj.find(key);
  if (v == nullptr || v->is_null() || !v->is_string()) return std::nullopt;
  return v->str_val;
}

}  // namespace

bool parse_reminder_status(std::string_view json, ReminderStatus& out) {
  Value root;
  if (!json_lite::parse(json, root) || !root.is_object()) return false;
  ReminderStatus parsed;
  parsed.enabled = root.bool_or("enabled", false);
  parsed.intensity = root.string_or("intensity", "normal");
  parsed.permission = root.string_or("permission", "unknown");
  parsed.last_checked_at = opt_number(root, "last_checked_at");
  parsed.last_error = opt_string(root, "last_error");
  parsed.autostart = root.bool_or("autostart", false);
  if (const Value* next = root.find("next"); next != nullptr && next->is_object()) {
    ReminderUpcoming upcoming;
    upcoming.title = next->string_or("title");
    if (const auto fire = opt_number(*next, "fire_at")) upcoming.fire_at = *fire;
    upcoming.detail = next->string_or("detail");
    parsed.next = upcoming;
  }
  out = parsed;
  return true;
}

ReminderStatusView describe_reminder_status(const ReminderStatus& status) {
  if (!status.enabled) {
    return ReminderStatusView{
        "Reminders off",
        "No reminders are delivered. Click to switch them on.",
        "off",
    };
  }
  if (status.permission == "denied" || status.last_error.has_value()) {
    return ReminderStatusView{
        "Reminders blocked",
        status.last_error.value_or(
            "The system does not allow notifications from this app."),
        "blocked",
    };
  }
  std::string next = "Nothing to remind in the next week.";
  if (status.next.has_value()) {
    next = "Next: " + status.next->title + ". " + status.next->detail +
           " Reminder fires at the scheduled time.";
  }
  return ReminderStatusView{
      "Reminders on",
      next + " They keep running when this window is closed.",
      "on",
  };
}

std::string format_reminder_pill(const ReminderStatusView& view) { return view.label; }

const char* reminder_pill_tone(const ReminderStatusView& view) {
  if (view.tone == "on") return "ok";
  if (view.tone == "blocked") return "error";
  return "muted";
}

}  // namespace rp::dashboard
