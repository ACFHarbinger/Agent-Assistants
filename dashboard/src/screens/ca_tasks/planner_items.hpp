#pragma once

// Qt-free client of /ca/planner/items. Wired into the ca-tasks screen so work
// items from Second-Mind sit beside workflow tasks instead of a parallel screen.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/json/json_util.hpp"

namespace rp::dashboard::ca_tasks {

struct PlannerSchedule {
  std::optional<double> starts_at;
  std::optional<double> ends_at;
  std::optional<double> due_at;
  bool all_day = false;
  std::string tz = "UTC";
};

struct PlannerProgress {
  double done = 0;
  int total = 0;
};

struct PlannerItem {
  std::string id;
  std::string title;
  std::string kind;
  std::string status;
  int64_t priority = 0;
  std::string parent;  // empty when none
  std::optional<PlannerSchedule> schedule;
  bool blocked = false;
  std::optional<PlannerProgress> progress;
  double created_at = 0;
};

struct PlannerStatusChange {
  std::string outcome;  // "applied" or "blocked"
  PlannerItem item;
  std::vector<PlannerItem> blockers;
};

struct PlannerTree {
  PlannerItem item;
  std::vector<PlannerTree> children;
};

bool parse_planner_item(const json_util::JsonValue& value, PlannerItem& out);
bool parse_planner_list(const std::string& body, std::vector<PlannerItem>& out,
                        std::string* error = nullptr);
bool parse_planner_item_body(const std::string& body, PlannerItem& out,
                             std::string* error = nullptr);
bool parse_planner_status_change(const std::string& body, PlannerStatusChange& out,
                                 std::string* error = nullptr);
bool parse_planner_tree(const std::string& body, PlannerTree& out, std::string* error = nullptr);

std::string planner_list_path(const std::string& kind, const std::string& status, bool inbox,
                              bool ready);
std::string planner_item_path(const std::string& id);
std::string planner_tree_path(const std::string& id);
std::string planner_create_body(const std::string& kind, const std::string& title,
                                const std::string& parent, int priority, double now);
std::string planner_status_body(const std::string& status, double now);
std::string planner_schedule_body(const PlannerSchedule& schedule);
std::string planner_move_body(const std::string& parent, double now);
std::string planner_prerequisite_body(const std::string& prerequisite, double now);

std::string planner_kind_label(const std::string& kind);
std::string planner_status_tone(const std::string& status);
int count_ready(const std::vector<PlannerItem>& items);
int count_blocked(const std::vector<PlannerItem>& items);

}  // namespace rp::dashboard::ca_tasks
