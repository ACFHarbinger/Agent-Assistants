#include <iostream>
#include <string>

#include "screens/ca_tasks/planner_items.hpp"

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
  using namespace rp::dashboard::ca_tasks;
  std::string error;

  const std::string item_json =
      R"({"id":"11111111-1111-1111-1111-111111111111","title":"Write","kind":"task",)"
      R"("status":"todo","priority":2,"parent":"22222222-2222-2222-2222-222222222222",)"
      R"("schedule":{"starts_at":null,"ends_at":null,"due_at":100.5,"all_day":false,"tz":"UTC"},)"
      R"("blocked":true,"progress":{"done":0.0,"total":1},"created_at":1.0})";
  PlannerItem item;
  check(parse_planner_item_body(item_json, item, &error), "item parses: " + error);
  check(item.title == "Write" && item.kind == "task" && item.blocked, "fields");
  check(item.schedule && item.schedule->due_at && *item.schedule->due_at == 100.5, "due");
  check(item.progress && item.progress->total == 1, "progress");
  check(planner_kind_label(item.kind) == "Task", "kind label");
  check(planner_status_tone("done") == "ok" && planner_status_tone("paused") == "warn", "tones");

  const std::string list_json = "[" + item_json + "]";
  std::vector<PlannerItem> listed;
  check(parse_planner_list(list_json, listed, &error) && listed.size() == 1, "list");
  check(count_blocked(listed) == 1 && count_ready(listed) == 0, "counts");

  PlannerStatusChange change;
  check(parse_planner_status_change(
            R"({"outcome":"blocked","blockers":[)" + item_json + R"(]})", change, &error) &&
            change.outcome == "blocked" && change.blockers.size() == 1,
        "blocked status");

  PlannerTree tree;
  check(parse_planner_tree(
            R"({"item":)" + item_json + R"(,"children":[]})", tree, &error) &&
            tree.children.empty() && tree.item.title == "Write",
        "tree");

  check(planner_list_path("task", "", true, false) == "/ca/planner/items?kind=task&inbox=true",
        "list path");
  check(planner_item_path("abc") == "/ca/planner/items/abc", "item path");
  const std::string created = planner_create_body("task", "Write", "", 0, 1.0);
  check(created.find("\"kind\":\"task\"") != std::string::npos, "create body kind");
  check(created.find("\"parent\":null") != std::string::npos, "create body parent");
  check(planner_status_body("done", 2.0).find("\"status\":\"done\"") != std::string::npos,
        "status body");
  PlannerSchedule schedule;
  schedule.due_at = 9.5;
  const std::string sched = planner_schedule_body(schedule);
  check(sched.find("\"due_at\":9.5") != std::string::npos, "schedule body");
  check(!parse_planner_list("{}", listed), "object is not a list");

  if (g_failures) {
    std::cerr << g_failures << " of " << g_checks << " checks failed\n";
    return 1;
  }
  std::cout << g_checks << " checks passed\n";
  return 0;
}
