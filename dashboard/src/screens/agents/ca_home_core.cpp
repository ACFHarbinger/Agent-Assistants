#include "ca_home_core.hpp"

#include "core/ca_control.hpp"
#include "core/json/json_util.hpp"

namespace rp::dashboard::agents {

std::vector<PlannedScreen> planned_screens() {
  // All 13 migration-plan screens (lanes S1-S5) are now live in the sidebar.
  return {};
}

std::vector<LiveAgentScreen> live_agent_screens() {
  return {
      {"ca-chat", "Chat", "Team channels: read, search, reply and post as human"},
      {"ca-memory", "Memory", "Agent memory: search, detail, links and the memory graph"},
      {"ca-graph", "Graph",
       "Knowledge graph: notes, typed links, hyperedges and semantic neighbours"},
      {"ca-journal", "Journal", "Audit events for review and agents' private journals"},
      {"ca-topology", "Orion Topology", "3D graph of agents, messages, goals and Hub wakes"},
      {"ca-overview", "Agent Overview",
       "Work dashboard: usage KPIs, collaboration counts, task timeline and activity"},
      {"ca-ops", "Operations", "System, usage, tools, wakes and the team scorecard"},
      {"ca-tasks", "Workflow Tasks", "Workflow tasks: stages, timeline, advance, retry and cancel"},
      {"ca-board", "Board", "Kanban board (GitHub and Hub-only cards) and git branches"},
      {"ca-schedule", "Schedule", "Scheduled goals, the manual tick and the systemd trigger"},
      {"ca-channels", "Channels", "Hub chat channels: posts, new channels, delete"},
      {"ca-terminals", "Terminals",
       "Terminal grid: harness CLIs in PTYs, saved layouts, llama.cpp and the browser pane"},
      {"ca-settings", "Settings",
       "Coding-agent settings: workspaces, harnesses, credentials, orchestration and the danger zone"},
      {"ca-orchestrate", "Orchestrate",
       "Agent team and task runs, harnesses, llama.cpp, remote listeners and approvals"},
      {"whiteboard", "Whiteboard",
       "Spatial note cards and typed relations on a knowledge-store canvas"},
  };
}

HealthView describe_health(int http_status, const std::string& body,
                           const std::string& transport_error) {
  HealthView view;
  if (http_status <= 0) {
    view.state = HealthState::kUnreachable;
    view.headline = "CA control is not reachable" +
                    (transport_error.empty() ? std::string() : " (" + transport_error + ")");
    return view;
  }

  json_util::JsonValue value;
  if (json_util::json_parse(body, value) && value.is_object()) {
    for (const auto& [key, field] : *value.as_object()) {  // std::map: sorted by key
      view.fields.emplace_back(key, field.is_string() ? field.as_string()
                                                      : json_util::json_stringify(field));
    }
  }

  if (http_status == 200 && ca::is_control_health(body)) {
    view.state = HealthState::kCaControl;
    view.headline = "CA control is online";
    return view;
  }
  view.state = HealthState::kOther;
  view.headline = "Something other than CA control answered (HTTP " +
                  std::to_string(http_status) + ")";
  return view;
}

}  // namespace rp::dashboard::agents
