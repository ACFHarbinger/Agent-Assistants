#pragma once

// Qt-free core model for the "Agent Traces" tab inside Command Telemetry (AGENT-TELEMETRY-V1).
// Parses the four read-only /api/telemetry/agent-traces/* routes, builds URL-encoded query
// strings, computes theme-token tones, formats token/rate summaries, and exports CSV.

#include <cstdint>
#include <string>
#include <vector>

#include "core/json/json_lite.hpp"
#include "core/screen.h"

namespace rp::dashboard::telemetry {

struct TraceFlag {
  std::string flag_id;
  std::string session_id;
  std::string event_id;
  std::string ts;
  std::string rule_id;
  std::string severity;
  std::string title;
  std::string evidence_json;
  bool resolved = false;
};

struct TraceStatusPill {
  std::string facet;
  std::string state;
  std::string label;
  std::string tone = "muted";
};

struct TraceArtifactRef {
  std::string path;
  std::string display_path;
  std::string name;
  std::string verdict;
  std::string tone = "info";
  std::string event_id;
  int64_t seq = 0;
  bool exists = false;
};

struct TraceSessionRow {
  std::string session_id;
  std::string agent;
  std::string model;
  std::string worktree;
  std::string branch;
  std::string started_at;
  std::string ended_at;
  std::string status;
  int64_t input_tokens = 0;
  int64_t output_tokens = 0;
  int64_t cache_tokens = 0;
  int64_t total_tokens = 0;
  int64_t event_count = 0;
  int64_t error_count = 0;
  int64_t high_flags = 0;
  int64_t medium_flags = 0;
  int64_t low_flags = 0;
  int64_t total_flags = 0;
  std::string max_severity = "CLEAN";
  TraceStatusPill status_pill;
  int64_t artifact_count = 0;
  std::string latest_artifact;
  std::string latest_output;
  bool has_last_input_context_tokens = false;
  int64_t last_input_context_tokens = 0;
  bool has_context_fill = false;
  double context_fill = 0.0;
  std::string last_event_at;
};

void parse_classroom_session_fields(const json_lite::Value& sv, TraceSessionRow& row);

struct TraceEventRow {
  std::string event_id;
  std::string session_id;
  int64_t seq = 0;
  std::string ts;
  std::string kind;
  std::string tool_name;
  std::string target_path;
  std::string command;
  int64_t exit_code = 0;
  bool has_exit_code = false;
  int64_t lines_added = 0;
  int64_t lines_deleted = 0;
  std::string summary;
  std::string raw_ref;
  bool is_error = false;
  bool is_loop = false;
  std::string max_flag_severity = "CLEAN";
  std::vector<TraceFlag> flags;
  std::vector<TraceArtifactRef> artifacts;
};

struct TraceHotspotRow {
  std::string target_path;
  int64_t touch_count = 0;
  int64_t session_count = 0;
  int64_t lines_added = 0;
  int64_t lines_deleted = 0;
  int64_t churn = 0;
  int64_t error_count = 0;
  int64_t retry_flag_count = 0;
  int64_t flag_count = 0;
  std::string max_severity = "CLEAN";
  std::vector<std::string> agents;
};

struct TraceCompareBucket {
  std::string key;
  std::string label;
  int64_t session_count = 0;
  int64_t event_count = 0;
  int64_t input_tokens = 0;
  int64_t output_tokens = 0;
  int64_t cache_tokens = 0;
  int64_t total_tokens = 0;
  double avg_tokens_per_session = 0.0;
  double failure_rate = 0.0;
  double session_failure_rate = 0.0;
  double loop_rate = 0.0;
  int64_t high_flags = 0;
  int64_t medium_flags = 0;
  int64_t low_flags = 0;
  int64_t total_flags = 0;
  int64_t scope_breach_count = 0;
  int64_t silent_drop_count = 0;
  int64_t claim_diff_mismatch_count = 0;
  int64_t retry_loop_count = 0;
  int64_t refusal_or_skip_count = 0;
  int64_t provider_rejection_count = 0;
};

struct TraceCompareDelta {
  bool valid = false;
  std::string from;
  std::string to;
  int64_t session_count = 0;
  int64_t total_tokens = 0;
  double avg_tokens_per_session = 0.0;
  double failure_rate = 0.0;
  double loop_rate = 0.0;
  int64_t high_flags = 0;
  int64_t total_flags = 0;
};

struct AgentTracesFilter {
  std::string agent;
  std::string severity;
  std::string worktree;
  std::string branch;
  std::string since;
};

struct AgentTracesSnapshot {
  bool db_exists = false;
  bool schema_ready = false;
  bool loaded = false;
  std::string notice;
  std::vector<std::string> known_agents;
  int64_t total_sessions = 0;
  std::vector<TraceSessionRow> sessions;
  std::string selected_session_id;
  std::vector<TraceEventRow> events;
  std::vector<TraceFlag> session_flags;
  std::vector<TraceArtifactRef> session_artifacts;
  std::vector<TraceHotspotRow> hotspots;
  std::string compare_mode = "agents";
  std::string compare_cutoff;
  std::string compare_agent_a;
  std::string compare_agent_b;
  std::vector<TraceCompareBucket> compare_buckets;
  TraceCompareDelta compare_delta;
};

void parse_agent_traces_sessions(const json_lite::Value& root, AgentTracesSnapshot& out);
void merge_agent_traces_sessions_page(const json_lite::Value& root, AgentTracesSnapshot& out);
void parse_agent_traces_events(const json_lite::Value& root, AgentTracesSnapshot& out);
void parse_agent_traces_hotspots(const json_lite::Value& root, AgentTracesSnapshot& out);
void parse_agent_traces_compare(const json_lite::Value& root, AgentTracesSnapshot& out);

std::vector<TraceSessionRow> filter_trace_sessions(const std::vector<TraceSessionRow>& rows,
                                                   const AgentTracesFilter& filter);

std::string percent_encode_component(const std::string& raw);
std::string build_agent_traces_sessions_path(const AgentTracesFilter& filter, int limit = 100,
                                            int offset = 0);
std::string build_agent_traces_events_path(const std::string& session_id, int limit = 1000,
                                          int offset = 0);
std::string build_agent_traces_hotspots_path(const AgentTracesFilter& filter, int limit = 50);
struct PinnedWatchTile {
  std::string agent;
  std::string session_id;
  std::string branch;
  std::string worktree;
  TraceStatusPill pill;
  std::string latest_artifact;
  std::string latest_output;
  int64_t event_count = 0;
  int64_t error_count = 0;
  bool pinned = false;
  bool has_session = false;
};

struct QuickOpenTarget {
  enum class Kind { None, ArtifactPreview, Navigate };
  Kind kind = Kind::None;
  std::string artifact_path;
  std::string label;
  rp::dashboard::NavigationRequest nav;
};

std::string build_agent_traces_compare_path(const AgentTracesFilter& filter,
                                            const std::string& mode,
                                            const std::string& agent_a,
                                            const std::string& agent_b,
                                            const std::string& cutoff);
std::string build_agent_traces_artifact_path(const std::string& path);

TraceStatusPill compute_session_status_pill(const TraceSessionRow& row);
std::vector<TraceArtifactRef> extract_trace_artifacts_from_event(const TraceEventRow& ev);
std::vector<std::string> toggle_pinned_agent(const std::vector<std::string>& current,
                                             const std::string& agent,
                                             std::size_t max_pins = 2);
std::vector<PinnedWatchTile> compute_agent_tiles(const AgentTracesSnapshot& snap,
                                                 const std::vector<std::string>& pinned_agents);
std::vector<PinnedWatchTile> compute_watch_tiles(const AgentTracesSnapshot& snap,
                                                 const std::vector<std::string>& pinned_agents);
QuickOpenTarget resolve_quick_open_target(const PinnedWatchTile& tile);

// Semantic theme tokens matching ui/theme/theme_colors.hpp ("error", "warn", "info", "ok", "muted").
const char* severity_tone(const std::string& severity);
const char* event_highlight_tone(const TraceEventRow& ev);

std::string format_token_count(int64_t tokens);
std::string format_rate_pct(double rate);
std::string format_step_detail(const TraceEventRow& ev);
std::string agent_traces_to_csv(const AgentTracesSnapshot& snap, const std::string& section);

}  // namespace rp::dashboard::telemetry
