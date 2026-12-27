// Qt-free v1.1 helpers for Agent Traces: two-part status pills, visual artifact
// extraction, pinned watch tiles, and quick-open route resolution (AGENT-TELEMETRY-V1).

#include "agent_traces_model.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>

namespace rp::dashboard::telemetry {

namespace {

std::string lower_copy(const std::string& s) {
  std::string out = s;
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

bool has_image_ext(const std::string& path) {
  const std::string lo = lower_copy(path);
  for (const char* ext : {".png", ".jpg", ".jpeg", ".webp", ".gif", ".bmp"}) {
    const std::size_t n = std::char_traits<char>::length(ext);
    if (lo.size() > n && lo.compare(lo.size() - n, n, ext) == 0) return true;
  }
  return false;
}

std::string basename_of(const std::string& path) {
  const auto slash = path.find_last_of('/');
  return slash == std::string::npos ? path : path.substr(slash + 1);
}

bool contains_any(const std::string& haystack, std::initializer_list<const char*> needles) {
  for (const char* n : needles) {
    if (haystack.find(n) != std::string::npos) return true;
  }
  return false;
}

}  // namespace

std::string build_agent_traces_artifact_path(const std::string& path) {
  if (path.empty()) return {};
  return "/api/telemetry/agent-traces/artifact?path=" + percent_encode_component(path);
}

TraceStatusPill compute_session_status_pill(const TraceSessionRow& row) {
  if (!row.status_pill.label.empty()) return row.status_pill;

  const std::string branch_lo = lower_copy(row.branch + " " + row.worktree + " " + row.latest_output);
  std::string facet = "Session";
  if (contains_any(branch_lo, {"playtest", "godot", "smoke"})) {
    facet = "Playtest";
  } else if (contains_any(branch_lo, {"batch", "comfy", "workflow", "slot-swap"})) {
    facet = "Batch";
  } else if (contains_any(branch_lo, {"dashboard", "telemetry", "ui-overhaul", "studio"})) {
    facet = "Dashboard";
  } else if (!row.latest_artifact.empty() || row.artifact_count > 0 || !row.latest_output.empty()) {
    facet = "Project files";
  }

  const std::string st = lower_copy(row.status);
  TraceStatusPill pill;
  pill.facet = facet;
  if (row.high_flags > 0) {
    pill.state = std::to_string(row.high_flags) + (row.high_flags == 1 ? " HIGH flag" : " HIGH flags");
    pill.tone = "error";
  } else if (st == "failed" || st == "error" || (row.error_count > 0 && st != "done")) {
    pill.state = (st == "failed" || st == "error") ? "Failed" : (std::to_string(row.error_count) + " err");
    pill.tone = "error";
  } else if (row.medium_flags > 0) {
    pill.state = std::to_string(row.medium_flags) + (row.medium_flags == 1 ? " flag" : " flags");
    pill.tone = "warn";
  } else if (st == "running" || st == "in_progress" || st == "active") {
    pill.state = "Running";
    pill.tone = "warn";
  } else if (st == "done" || st == "completed" || st == "ok" || st == "success") {
    if (row.artifact_count > 0 || !row.latest_artifact.empty()) {
      pill.state = "Captured";
    } else if (facet == "Playtest" || facet == "Dashboard") {
      pill.state = "Verified";
    } else {
      pill.state = "Done";
    }
    pill.tone = "ok";
  } else if (row.artifact_count > 0 || !row.latest_artifact.empty()) {
    pill.state = "Captured";
    pill.tone = "info";
  } else if (row.event_count > 0) {
    pill.state = "Active";
    pill.tone = "info";
  } else {
    pill.state = "Idle";
    pill.tone = "muted";
  }
  pill.label = pill.facet + " | " + pill.state;
  return pill;
}

std::vector<TraceArtifactRef> extract_trace_artifacts_from_event(const TraceEventRow& ev) {
  std::vector<TraceArtifactRef> out;
  std::set<std::string> seen;

  auto push_if_image = [&](const std::string& candidate) {
    if (candidate.empty() || !has_image_ext(candidate)) return;
    const std::string key = lower_copy(candidate);
    if (!seen.insert(key).second) return;
    TraceArtifactRef ref;
    ref.path = candidate;
    ref.display_path = candidate;
    ref.name = basename_of(candidate);
    ref.event_id = ev.event_id;
    ref.seq = ev.seq;
    ref.exists = true;
    if (!ev.flags.empty()) {
      const auto& f = ev.flags.front();
      ref.tone = severity_tone(f.severity);
      ref.verdict = "FLAGGED [" + f.severity + "] " + f.rule_id + " · " + f.title;
    } else if (ev.is_error) {
      ref.tone = "error";
      ref.verdict = "ERROR · " + (ev.summary.empty() ? std::string("failed") : ev.summary);
    } else if (ev.has_exit_code && ev.exit_code == 0) {
      ref.tone = "ok";
      ref.verdict = "PASS · exit 0 · " + (ev.summary.empty() ? std::string("verified") : ev.summary);
    } else {
      ref.tone = "info";
      ref.verdict = "CAPTURED · " + (ev.summary.empty() ? ref.name : ev.summary);
    }
    out.push_back(std::move(ref));
  };

  push_if_image(ev.target_path);
  push_if_image(ev.raw_ref);
  return out;
}

std::vector<std::string> toggle_pinned_agent(const std::vector<std::string>& current,
                                             const std::string& agent,
                                             std::size_t max_pins) {
  const std::string key = lower_copy(agent);
  if (key.empty() || max_pins == 0) return current;

  std::vector<std::string> out;
  bool removed = false;
  for (const auto& item : current) {
    if (lower_copy(item) == key) {
      removed = true;
      continue;
    }
    if (!item.empty()) out.push_back(lower_copy(item));
  }
  if (!removed) {
    while (out.size() >= max_pins) out.erase(out.begin());
    out.push_back(key);
  }
  return out;
}

std::vector<PinnedWatchTile> compute_agent_tiles(const AgentTracesSnapshot& snap,
                                                 const std::vector<std::string>& pinned_agents) {
  std::set<std::string> pinned_set;
  for (const auto& p : pinned_agents) {
    if (!p.empty()) pinned_set.insert(lower_copy(p));
  }

  // Pick the most recent session per agent (sessions arrive sorted DESC by started_at).
  std::map<std::string, TraceSessionRow> latest;
  std::vector<std::string> order;
  for (const auto& s : snap.sessions) {
    const std::string key = lower_copy(s.agent);
    if (key.empty()) continue;
    if (latest.find(key) == latest.end()) {
      latest.emplace(key, s);
      order.push_back(key);
    }
  }
  for (const auto& a : snap.known_agents) {
    const std::string key = lower_copy(a);
    if (!key.empty() && latest.find(key) == latest.end()) order.push_back(key);
  }

  std::vector<PinnedWatchTile> tiles;
  for (const auto& key : order) {
    PinnedWatchTile t;
    t.agent = key;
    t.pinned = pinned_set.count(key) > 0;
    if (const auto it = latest.find(key); it != latest.end()) {
      const auto& s = it->second;
      t.has_session = true;
      t.session_id = s.session_id;
      t.branch = s.branch;
      t.worktree = s.worktree;
      t.pill = compute_session_status_pill(s);
      t.latest_artifact = s.latest_artifact;
      t.latest_output = s.latest_output.empty() ? s.latest_artifact : s.latest_output;
      t.event_count = s.event_count;
      t.error_count = s.error_count;
    } else {
      t.pill = {"Session", "Idle", "Session | Idle", "muted"};
    }
    tiles.push_back(std::move(t));
  }
  return tiles;
}

std::vector<PinnedWatchTile> compute_watch_tiles(const AgentTracesSnapshot& snap,
                                                 const std::vector<std::string>& pinned_agents) {
  if (pinned_agents.empty()) return {};
  const auto all = compute_agent_tiles(snap, pinned_agents);
  std::map<std::string, PinnedWatchTile> by_agent;
  for (const auto& t : all) by_agent.emplace(lower_copy(t.agent), t);

  std::vector<PinnedWatchTile> out;
  for (const auto& raw : pinned_agents) {
    const std::string key = lower_copy(raw);
    if (key.empty()) continue;
    if (const auto it = by_agent.find(key); it != by_agent.end()) {
      out.push_back(it->second);
    } else {
      PinnedWatchTile fallback;
      fallback.agent = key;
      fallback.pinned = true;
      fallback.pill = {"Session", "Idle", "Session | Idle", "muted"};
      out.push_back(std::move(fallback));
    }
    if (out.size() >= 2) break;
  }
  return out;
}

QuickOpenTarget resolve_quick_open_target(const PinnedWatchTile& tile) {
  QuickOpenTarget target;
  if (!tile.latest_artifact.empty() && has_image_ext(tile.latest_artifact)) {
    target.kind = QuickOpenTarget::Kind::ArtifactPreview;
    target.artifact_path = tile.latest_artifact;
    target.label = basename_of(tile.latest_artifact);
    return target;
  }
  if (!tile.latest_output.empty() && has_image_ext(tile.latest_output)) {
    target.kind = QuickOpenTarget::Kind::ArtifactPreview;
    target.artifact_path = tile.latest_output;
    target.label = basename_of(tile.latest_output);
    return target;
  }
  const std::string lo = lower_copy(tile.latest_output);
  if (contains_any(lo, {"game/art/", "temp/renders/"})) {
    target.kind = QuickOpenTarget::Kind::Navigate;
    target.nav.screen_id = "review";
    target.label = "Review";
    return target;
  }
  if (contains_any(lo, {"dashboard/", "cmakelists"})) {
    target.kind = QuickOpenTarget::Kind::Navigate;
    target.nav.screen_id = "jobs";
    target.label = "Jobs";
    return target;
  }
  return target;
}

}  // namespace rp::dashboard::telemetry
