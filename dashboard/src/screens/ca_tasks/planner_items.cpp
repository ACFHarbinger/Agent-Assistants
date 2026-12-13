#include "planner_items.hpp"

#include <functional>

#include "screens/ca_tasks/ca_reply.hpp"

namespace rp::dashboard::ca_tasks {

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

bool parse_schedule(const JsonValue& value, PlannerSchedule& out) {
  if (!value.is_object()) return false;
  out = PlannerSchedule{};
  out.starts_at = opt_num_field(value, "starts_at");
  out.ends_at = opt_num_field(value, "ends_at");
  out.due_at = opt_num_field(value, "due_at");
  out.all_day = bool_field(value, "all_day");
  out.tz = str_field(value, "tz", "UTC");
  return true;
}

JsonValue num_or_null(const std::optional<double>& value) {
  return value ? JsonValue(*value) : JsonValue(nullptr);
}

}  // namespace

bool parse_planner_item(const JsonValue& value, PlannerItem& out) {
  if (!value.is_object()) return false;
  out = PlannerItem{};
  out.id = str_field(value, "id");
  if (out.id.empty()) return false;
  out.title = str_field(value, "title");
  out.kind = str_field(value, "kind");
  out.status = str_field(value, "status");
  out.priority = int_field(value, "priority");
  out.parent = str_field(value, "parent");
  out.blocked = bool_field(value, "blocked");
  out.created_at = opt_num_field(value, "created_at").value_or(0);
  if (const auto* schedule = value.find("schedule"); schedule && schedule->is_object()) {
    PlannerSchedule parsed;
    if (parse_schedule(*schedule, parsed)) out.schedule = parsed;
  }
  if (const auto* progress = value.find("progress"); progress && progress->is_object()) {
    PlannerProgress parsed;
    parsed.done = opt_num_field(*progress, "done").value_or(0);
    parsed.total = static_cast<int>(int_field(*progress, "total"));
    out.progress = parsed;
  }
  return true;
}

bool parse_planner_list(const std::string& body, std::vector<PlannerItem>& out, std::string* error) {
  out.clear();
  JsonValue root;
  if (!parse_root(body, root, error)) return false;
  if (!root.is_array()) {
    if (error) *error = "reply is not a list of planner items";
    return false;
  }
  for (const auto& item : *root.as_array()) {
    PlannerItem parsed;
    if (parse_planner_item(item, parsed)) out.push_back(std::move(parsed));
  }
  return true;
}

bool parse_planner_item_body(const std::string& body, PlannerItem& out, std::string* error) {
  JsonValue root;
  if (!parse_root(body, root, error)) return false;
  if (!parse_planner_item(root, out)) {
    if (error) *error = "reply is not a planner item";
    return false;
  }
  return true;
}

bool parse_planner_status_change(const std::string& body, PlannerStatusChange& out,
                                 std::string* error) {
  JsonValue root;
  if (!parse_root(body, root, error)) return false;
  if (!root.is_object()) {
    if (error) *error = "reply is not a status change";
    return false;
  }
  out = PlannerStatusChange{};
  out.outcome = str_field(root, "outcome");
  if (const auto* item = root.find("item"); item) parse_planner_item(*item, out.item);
  if (const auto* blockers = root.find("blockers"); blockers && blockers->is_array()) {
    for (const auto& blocker : *blockers->as_array()) {
      PlannerItem parsed;
      if (parse_planner_item(blocker, parsed)) out.blockers.push_back(std::move(parsed));
    }
  }
  return out.outcome == "applied" || out.outcome == "blocked";
}

bool parse_planner_tree(const std::string& body, PlannerTree& out, std::string* error) {
  JsonValue root;
  if (!parse_root(body, root, error)) return false;
  std::function<bool(const JsonValue&, PlannerTree&)> walk = [&](const JsonValue& value,
                                                                 PlannerTree& node) {
    if (!value.is_object()) return false;
    const auto* item = value.find("item");
    if (!item || !parse_planner_item(*item, node.item)) return false;
    node.children.clear();
    if (const auto* children = value.find("children"); children && children->is_array()) {
      for (const auto& child : *children->as_array()) {
        PlannerTree parsed;
        if (walk(child, parsed)) node.children.push_back(std::move(parsed));
      }
    }
    return true;
  };
  if (!walk(root, out)) {
    if (error) *error = "reply is not a planner tree";
    return false;
  }
  return true;
}

std::string planner_list_path(const std::string& kind, const std::string& status, bool inbox,
                              bool ready) {
  std::string path = "/ca/planner/items";
  std::string sep = "?";
  auto add = [&](const std::string& key, const std::string& value) {
    if (value.empty()) return;
    path += sep + key + "=" + json_util::url_encode(value);
    sep = "&";
  };
  add("kind", kind);
  add("status", status);
  if (inbox) add("inbox", "true");
  if (ready) add("ready", "true");
  return path;
}

std::string planner_item_path(const std::string& id) { return "/ca/planner/items/" + id; }
std::string planner_tree_path(const std::string& id) { return "/ca/planner/items/" + id + "/tree"; }

std::string planner_create_body(const std::string& kind, const std::string& title,
                                const std::string& parent, int priority, double now) {
  JsonObject obj{{"kind", JsonValue(kind)},
                 {"title", JsonValue(title)},
                 {"priority", JsonValue(priority)},
                 {"now", JsonValue(now)}};
  if (!parent.empty()) obj.emplace("parent", JsonValue(parent));
  else obj.emplace("parent", JsonValue(nullptr));
  return json_util::json_stringify(JsonValue(std::move(obj)));
}

std::string planner_status_body(const std::string& status, double now) {
  return json_util::json_stringify(JsonValue(JsonObject{{"status", JsonValue(status)},
                                                        {"now", JsonValue(now)}}));
}

std::string planner_schedule_body(const PlannerSchedule& schedule) {
  JsonObject inner{{"starts_at", num_or_null(schedule.starts_at)},
                   {"ends_at", num_or_null(schedule.ends_at)},
                   {"due_at", num_or_null(schedule.due_at)},
                   {"all_day", JsonValue(schedule.all_day)},
                   {"tz", JsonValue(schedule.tz)}};
  return json_util::json_stringify(
      JsonValue(JsonObject{{"schedule", JsonValue(std::move(inner))}}));
}

std::string planner_move_body(const std::string& parent, double now) {
  JsonObject obj{{"now", JsonValue(now)}};
  obj.emplace("parent", parent.empty() ? JsonValue(nullptr) : JsonValue(parent));
  return json_util::json_stringify(JsonValue(std::move(obj)));
}

std::string planner_prerequisite_body(const std::string& prerequisite, double now) {
  return json_util::json_stringify(JsonValue(JsonObject{{"prerequisite", JsonValue(prerequisite)},
                                                        {"now", JsonValue(now)}}));
}

std::string planner_kind_label(const std::string& kind) {
  if (kind == "task") return "Task";
  if (kind == "project") return "Project";
  if (kind == "area") return "Area";
  return kind;
}

std::string planner_status_tone(const std::string& status) {
  if (status == "done") return "ok";
  if (status == "in_progress") return "ok";
  if (status == "paused") return "warn";
  if (status == "dropped") return "muted";
  return "muted";
}

int count_ready(const std::vector<PlannerItem>& items) {
  int n = 0;
  for (const auto& item : items) {
    if (!item.blocked && item.status != "done" && item.status != "dropped") ++n;
  }
  return n;
}

int count_blocked(const std::vector<PlannerItem>& items) {
  int n = 0;
  for (const auto& item : items) {
    if (item.blocked) ++n;
  }
  return n;
}

}  // namespace rp::dashboard::ca_tasks
