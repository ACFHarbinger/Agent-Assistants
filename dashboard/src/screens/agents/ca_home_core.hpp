#pragma once

// Qt-free core of the "ca-home" screen (Agents Home): what the CA control
// /health reply says, and the live Agents screens available in the sidebar.

#include <string>
#include <utility>
#include <vector>

namespace rp::dashboard::agents {

struct PlannedScreen {
  std::string id;       // future screen id, e.g. "ca-chat"
  std::string label;    // nav label
  std::string lane;     // the plan lane that builds it, e.g. "S1"
  std::string replaces; // the React view it replaces
};

struct LiveAgentScreen {
  std::string id;       // screen id, e.g. "ca-chat"
  std::string label;    // sidebar nav label
  std::string summary;  // concise description of what the screen provides
};

// Remaining unbuilt Agents screens from docs/planning/dashboard-migration.md §5.
// Empty once all planned Agents screens are live in the sidebar.
std::vector<PlannedScreen> planned_screens();

// All live Agents screens registered in the sidebar (excluding ca-home itself), in nav order.
std::vector<LiveAgentScreen> live_agent_screens();

enum class HealthState {
  kUnreachable,  // no HTTP reply (connection refused, timeout)
  kOther,        // an HTTP reply that is not CA control (Rogue Play's control, anything else)
  kCaControl,    // CA control answered
};

struct HealthView {
  HealthState state = HealthState::kUnreachable;
  std::string headline;                                      // one line for the status card
  std::vector<std::pair<std::string, std::string>> fields;  // top-level /health keys, sorted
};

// Describes one GET /health reply. `http_status` is 0 when no reply arrived;
// `transport_error` is then the reason.
HealthView describe_health(int http_status, const std::string& body,
                           const std::string& transport_error);

}  // namespace rp::dashboard::agents
