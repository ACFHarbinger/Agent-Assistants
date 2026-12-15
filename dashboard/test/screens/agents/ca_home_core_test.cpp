// ca-home core: the planned Agents screens and how a /health reply is described.

#include <iostream>
#include <set>
#include <string>

#include "screens/agents/ca_home_core.hpp"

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
  using namespace rp::dashboard::agents;

  // All migration-plan screens are now live in the sidebar: none remain "still to come".
  const auto planned = planned_screens();
  check(planned.empty(), "no stale planned Agents screens remain");

  // Live Agents screens: 15 screens in nav order, unique ids, non-empty labels/summaries.
  const auto live = live_agent_screens();
  check(live.size() == 15, "fifteen live Agents screens");
  std::set<std::string> ids;
  bool all_labeled = true;
  for (const auto& screen : live) {
    ids.insert(screen.id);
    all_labeled = all_labeled && !screen.label.empty() && !screen.summary.empty();
  }
  check(ids.size() == live.size(), "live screen ids are unique");
  check(all_labeled, "every live screen has a label and summary");
  check(ids.count("ca-home") == 0, "ca-home itself is not duplicated in live_agent_screens");
  check(ids.count("ca-chat") == 1 && ids.count("ca-graph") == 1 &&
            ids.count("ca-terminals") == 1 && ids.count("ca-topology") == 1 &&
            ids.count("whiteboard") == 1,
        "chat, graph, terminals, topology and whiteboard are listed as live");

  // Health descriptions.
  const auto down = describe_health(0, "", "Connection refused");
  check(down.state == HealthState::kUnreachable, "no reply is unreachable");
  check(down.headline.find("Connection refused") != std::string::npos, "reason in the headline");
  check(down.fields.empty(), "no fields without a reply");

  const auto up = describe_health(200, R"({"service": "ca-control", "ok": true, "port": 8878})", "");
  check(up.state == HealthState::kCaControl, "ca-control reply is online");
  check(up.fields.size() == 3 && up.fields[0].first == "ok" && up.fields[0].second == "true" &&
            up.fields[1].first == "port" && up.fields[1].second == "8878" &&
            up.fields[2].first == "service" && up.fields[2].second == "ca-control",
        "fields sorted by key, strings unquoted");

  const auto rp = describe_health(200, R"({"ok": true, "service": "rogue-play-dashboard"})", "");
  check(rp.state == HealthState::kOther, "Rogue Play's control server is not CA control");
  check(rp.fields.size() == 2, "its fields are still shown");

  const auto not_found = describe_health(404, "not found", "");
  check(not_found.state == HealthState::kOther &&
            not_found.headline.find("404") != std::string::npos,
        "an HTTP error is something else, with its status");

  std::cout << "ca_home_core_tests: " << g_checks - g_failures << "/" << g_checks << " passed\n";
  return g_failures == 0 ? 0 : 1;
}
