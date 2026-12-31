// Qt-free core model for the "Agent Traces" tab inside Command Telemetry.

#include "agent_traces_model.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <sstream>

#include "telemetry_model.hpp"

namespace rp::dashboard::telemetry {

namespace {

double num_of(const json_lite::Value* v) {
  if (!v || !v->is_number()) return 0.0;
  return v->type == json_lite::Value::Type::Int ? static_cast<double>(v->int_val) : v->double_val;
}

std::string to_lower_copy(const std::string& s) {
  std::string out = s;
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

std::string to_upper_copy(const std::string& s) {
  std::string out = s;
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
  return out;
}

TraceFlag parse_flag_obj(const json_lite::Value& fv) {
  TraceFlag f;
  f.flag_id = fv.string_or("flag_id");
  f.session_id = fv.string_or("session_id");
  f.event_id = fv.string_or("event_id");
  f.ts = fv.string_or("ts");
  f.rule_id = fv.string_or("rule_id");
  f.severity = to_upper_copy(fv.string_or("severity", "LOW"));
  f.title = fv.string_or("title");
  f.evidence_json = fv.string_or("evidence_json");
  f.resolved = fv.bool_or("resolved", false);
  return f;
}

TraceArtifactRef parse_artifact_obj(const json_lite::Value& av) {
  TraceArtifactRef a;
  a.path = av.string_or("path");
  a.display_path = av.string_or("display_path", a.path);
  a.name = av.string_or("name");
  if (a.name.empty() && !a.display_path.empty()) {
    const auto slash = a.display_path.find_last_of('/');
    a.name = slash == std::string::npos ? a.display_path : a.display_path.substr(slash + 1);
  }
  a.verdict = av.string_or("verdict");
  a.tone = av.string_or("tone", "info");
  a.event_id = av.string_or("event_id");
  a.seq = av.int_or("seq", 0);
  a.exists = av.bool_or("exists", false);
  return a;
}

void append_query_param(std::string& qs, const std::string& key, const std::string& value) {
  if (value.empty()) return;
  qs += qs.empty() ? '?' : '&';
  qs += key;
  qs += '=';
  qs += percent_encode_component(value);
}

}  // namespace

void parse_agent_traces_sessions(const json_lite::Value& root, AgentTracesSnapshot& out) {
  if (!root.is_object()) return;
  out.loaded = true;
  out.db_exists = root.bool_or("db_exists", false);
  out.schema_ready = root.bool_or("schema_ready", out.db_exists);
  out.notice = root.string_or("notice");
  out.total_sessions = root.int_or("total", 0);

  if (const auto* agents = root.find("agents"); agents && agents->is_array()) {
    out.known_agents.clear();
    for (const auto& av : agents->arr_val) {
      if (av.is_string() && !av.str_val.empty()) out.known_agents.push_back(av.str_val);
    }
  }

  out.sessions.clear();
  const auto* list = root.find("sessions");
  if (!list || !list->is_array()) return;
  for (const auto& sv : list->arr_val) {
    if (!sv.is_object()) continue;
    TraceSessionRow row;
    row.session_id = sv.string_or("session_id");
    row.agent = sv.string_or("agent");
    row.model = sv.string_or("model");
    row.worktree = sv.string_or("worktree");
    row.branch = sv.string_or("branch");
    row.started_at = sv.string_or("started_at");
    row.ended_at = sv.string_or("ended_at");
    row.status = sv.string_or("status");
    row.input_tokens = sv.int_or("input_tokens", 0);
    row.output_tokens = sv.int_or("output_tokens", 0);
    row.cache_tokens = sv.int_or("cache_tokens", 0);
    row.total_tokens =
        sv.int_or("total_tokens", row.input_tokens + row.output_tokens + row.cache_tokens);
    row.event_count = sv.int_or("event_count", 0);
    row.error_count = sv.int_or("error_count", 0);
    row.max_severity = to_upper_copy(sv.string_or("max_severity", "CLEAN"));
    if (const auto* fc = sv.find("flag_counts"); fc && fc->is_object()) {
      row.high_flags = fc->int_or("HIGH", 0);
      row.medium_flags = fc->int_or("MEDIUM", 0);
      row.low_flags = fc->int_or("LOW", 0);
      row.total_flags = fc->int_or("total", row.high_flags + row.medium_flags + row.low_flags);
    }
    row.artifact_count = sv.int_or("artifact_count", 0);
    row.latest_artifact = sv.string_or("latest_artifact");
    row.latest_output = sv.string_or("latest_output");
    parse_classroom_session_fields(sv, row);
    if (const auto* sp = sv.find("status_pill"); sp && sp->is_object()) {
      row.status_pill.facet = sp->string_or("facet");
      row.status_pill.state = sp->string_or("state");
      row.status_pill.label = sp->string_or("label");
      row.status_pill.tone = sp->string_or("tone", "muted");
    }
    if (row.status_pill.label.empty()) row.status_pill = compute_session_status_pill(row);
    out.sessions.push_back(std::move(row));
  }
}

void merge_agent_traces_sessions_page(const json_lite::Value& root, AgentTracesSnapshot& out) {
  AgentTracesSnapshot page;
  parse_agent_traces_sessions(root, page);
  out.loaded = true;
  out.db_exists = page.db_exists;
  out.schema_ready = page.schema_ready;
  if (!page.notice.empty()) out.notice = page.notice;
  out.total_sessions = page.total_sessions;
  if (!page.known_agents.empty()) out.known_agents = page.known_agents;
  for (auto& row : page.sessions) {
    bool found = false;
    for (const auto& existing : out.sessions) {
      if (existing.session_id == row.session_id) {
        found = true;
        break;
      }
    }
    if (!found) out.sessions.push_back(std::move(row));
  }
}

void parse_agent_traces_events(const json_lite::Value& root, AgentTracesSnapshot& out) {
  if (!root.is_object()) return;
  out.db_exists = root.bool_or("db_exists", out.db_exists);
  out.selected_session_id = root.string_or("session_id", out.selected_session_id);

  out.session_flags.clear();
  if (const auto* flags = root.find("flags"); flags && flags->is_array()) {
    for (const auto& fv : flags->arr_val) {
      if (fv.is_object()) out.session_flags.push_back(parse_flag_obj(fv));
    }
  }

  out.session_artifacts.clear();
  if (const auto* arts = root.find("artifacts"); arts && arts->is_array()) {
    for (const auto& av : arts->arr_val) {
      if (av.is_object()) out.session_artifacts.push_back(parse_artifact_obj(av));
    }
  }

  out.events.clear();
  const auto* evs = root.find("events");
  if (!evs || !evs->is_array()) return;
  for (const auto& ev : evs->arr_val) {
    if (!ev.is_object()) continue;
    TraceEventRow row;
    row.event_id = ev.string_or("event_id");
    row.session_id = ev.string_or("session_id");
    row.seq = ev.int_or("seq", 0);
    row.ts = ev.string_or("ts");
    row.kind = ev.string_or("kind");
    row.tool_name = ev.string_or("tool_name");
    row.target_path = ev.string_or("target_path");
    row.command = ev.string_or("command");
    if (const auto* ec = ev.find("exit_code"); ec && ec->is_number()) {
      row.has_exit_code = true;
      row.exit_code = static_cast<int64_t>(num_of(ec));
    }
    row.lines_added = ev.int_or("lines_added", 0);
    row.lines_deleted = ev.int_or("lines_deleted", 0);
    row.summary = ev.string_or("summary");
    row.raw_ref = ev.string_or("raw_ref");
    row.is_error = ev.bool_or("is_error",
                              to_lower_copy(row.kind) == "error" ||
                                  (row.has_exit_code && row.exit_code != 0));
    row.is_loop = ev.bool_or("is_loop", false);
    row.max_flag_severity = to_upper_copy(ev.string_or("max_flag_severity", "CLEAN"));
    if (const auto* eflags = ev.find("flags"); eflags && eflags->is_array()) {
      for (const auto& fv : eflags->arr_val) {
        if (fv.is_object()) row.flags.push_back(parse_flag_obj(fv));
      }
    }
    if (const auto* earts = ev.find("artifacts"); earts && earts->is_array()) {
      for (const auto& av : earts->arr_val) {
        if (av.is_object()) row.artifacts.push_back(parse_artifact_obj(av));
      }
    } else {
      row.artifacts = extract_trace_artifacts_from_event(row);
    }
    out.events.push_back(std::move(row));
  }
  if (out.session_artifacts.empty()) {
    for (const auto& ev : out.events) {
      for (const auto& art : ev.artifacts) out.session_artifacts.push_back(art);
    }
  }
}

void parse_agent_traces_hotspots(const json_lite::Value& root, AgentTracesSnapshot& out) {
  if (!root.is_object()) return;
  out.db_exists = root.bool_or("db_exists", out.db_exists);
  out.hotspots.clear();
  const auto* list = root.find("hotspots");
  if (!list || !list->is_array()) return;
  for (const auto& hv : list->arr_val) {
    if (!hv.is_object()) continue;
    TraceHotspotRow row;
    row.target_path = hv.string_or("target_path");
    row.touch_count = hv.int_or("touch_count", 0);
    row.session_count = hv.int_or("session_count", 0);
    row.lines_added = hv.int_or("lines_added", 0);
    row.lines_deleted = hv.int_or("lines_deleted", 0);
    row.churn = hv.int_or("churn", row.lines_added + row.lines_deleted);
    row.error_count = hv.int_or("error_count", 0);
    row.retry_flag_count = hv.int_or("retry_flag_count", 0);
    row.flag_count = hv.int_or("flag_count", 0);
    row.max_severity = to_upper_copy(hv.string_or("max_severity", "CLEAN"));
    if (const auto* ag = hv.find("agents"); ag && ag->is_array()) {
      for (const auto& av : ag->arr_val) {
        if (av.is_string() && !av.str_val.empty()) row.agents.push_back(av.str_val);
      }
    }
    out.hotspots.push_back(std::move(row));
  }
}

void parse_agent_traces_compare(const json_lite::Value& root, AgentTracesSnapshot& out) {
  if (!root.is_object()) return;
  out.db_exists = root.bool_or("db_exists", out.db_exists);
  out.compare_mode = root.string_or("mode", "agents");
  out.compare_cutoff = root.string_or("cutoff");
  out.compare_agent_a = root.string_or("agent_a");
  out.compare_agent_b = root.string_or("agent_b");

  out.compare_buckets.clear();
  if (const auto* buckets = root.find("buckets"); buckets && buckets->is_array()) {
    for (const auto& bv : buckets->arr_val) {
      if (!bv.is_object()) continue;
      TraceCompareBucket b;
      b.key = bv.string_or("key");
      b.label = bv.string_or("label", b.key);
      b.session_count = bv.int_or("session_count", 0);
      b.event_count = bv.int_or("event_count", 0);
      b.input_tokens = bv.int_or("input_tokens", 0);
      b.output_tokens = bv.int_or("output_tokens", 0);
      b.cache_tokens = bv.int_or("cache_tokens", 0);
      b.total_tokens = bv.int_or("total_tokens", b.input_tokens + b.output_tokens + b.cache_tokens);
      b.avg_tokens_per_session = num_of(bv.find("avg_tokens_per_session"));
      b.failure_rate = num_of(bv.find("failure_rate"));
      b.session_failure_rate = num_of(bv.find("session_failure_rate"));
      b.loop_rate = num_of(bv.find("loop_rate"));
      if (const auto* fc = bv.find("flag_counts"); fc && fc->is_object()) {
        b.high_flags = fc->int_or("HIGH", 0);
        b.medium_flags = fc->int_or("MEDIUM", 0);
        b.low_flags = fc->int_or("LOW", 0);
        b.total_flags = fc->int_or("total", b.high_flags + b.medium_flags + b.low_flags);
      }
      if (const auto* rc = bv.find("rule_counts"); rc && rc->is_object()) {
        b.scope_breach_count = rc->int_or("SCOPE_BREACH", 0);
        b.silent_drop_count = rc->int_or("SILENT_DROP", 0);
        b.claim_diff_mismatch_count = rc->int_or("CLAIM_DIFF_MISMATCH", 0);
        b.retry_loop_count = rc->int_or("RETRY_LOOP", 0);
        b.refusal_or_skip_count = rc->int_or("REFUSAL_OR_SKIP", 0);
        b.provider_rejection_count = rc->int_or("PROVIDER_REJECTION", 0);
      }
      out.compare_buckets.push_back(std::move(b));
    }
  }

  out.compare_delta = TraceCompareDelta{};
  if (const auto* dv = root.find("delta"); dv && dv->is_object()) {
    out.compare_delta.valid = true;
    out.compare_delta.from = dv->string_or("from");
    out.compare_delta.to = dv->string_or("to");
    out.compare_delta.session_count = dv->int_or("session_count", 0);
    out.compare_delta.total_tokens = dv->int_or("total_tokens", 0);
    out.compare_delta.avg_tokens_per_session = num_of(dv->find("avg_tokens_per_session"));
    out.compare_delta.failure_rate = num_of(dv->find("failure_rate"));
    out.compare_delta.loop_rate = num_of(dv->find("loop_rate"));
    out.compare_delta.high_flags = dv->int_or("high_flags", 0);
    out.compare_delta.total_flags = dv->int_or("total_flags", 0);
  }
}

std::vector<TraceSessionRow> filter_trace_sessions(const std::vector<TraceSessionRow>& rows,
                                                   const AgentTracesFilter& filter) {
  const std::string want_agent = to_lower_copy(filter.agent);
  const std::string want_sev = to_upper_copy(filter.severity);
  std::vector<TraceSessionRow> out;
  for (const auto& row : rows) {
    if (!want_agent.empty() && to_lower_copy(row.agent) != want_agent) continue;
    if (!want_sev.empty() && want_sev != "ALL" && to_upper_copy(row.max_severity) != want_sev) {
      continue;
    }
    if (!filter.worktree.empty() && !matches_query(row.worktree, filter.worktree)) continue;
    if (!filter.branch.empty() && !matches_query(row.branch, filter.branch)) continue;
    if (!filter.since.empty() && row.started_at < filter.since) continue;
    out.push_back(row);
  }
  return out;
}

std::string percent_encode_component(const std::string& raw) {
  static constexpr char kHex[] = "0123456789ABCDEF";
  std::string out;
  out.reserve(raw.size());
  for (unsigned char c : raw) {
    const bool unreserved = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' ||
                            c == '~';
    if (unreserved) {
      out.push_back(static_cast<char>(c));
    } else {
      out.push_back('%');
      out.push_back(kHex[(c >> 4) & 0x0F]);
      out.push_back(kHex[c & 0x0F]);
    }
  }
  return out;
}

std::string build_agent_traces_sessions_path(const AgentTracesFilter& filter, int limit, int offset) {
  std::string qs;
  append_query_param(qs, "agent", filter.agent);
  if (!filter.severity.empty() && to_upper_copy(filter.severity) != "ALL") {
    append_query_param(qs, "severity", to_upper_copy(filter.severity));
  }
  append_query_param(qs, "worktree", filter.worktree);
  append_query_param(qs, "branch", filter.branch);
  append_query_param(qs, "since", filter.since);
  append_query_param(qs, "limit", std::to_string(std::max(1, limit)));
  if (offset > 0) append_query_param(qs, "offset", std::to_string(offset));
  return "/api/telemetry/agent-traces/sessions" + qs;
}

std::string build_agent_traces_events_path(const std::string& session_id, int limit, int offset) {
  std::string qs;
  append_query_param(qs, "limit", std::to_string(std::max(1, limit)));
  if (offset > 0) append_query_param(qs, "offset", std::to_string(offset));
  return "/api/telemetry/agent-traces/sessions/" + percent_encode_component(session_id) +
         "/events" + qs;
}

std::string build_agent_traces_hotspots_path(const AgentTracesFilter& filter, int limit) {
  std::string qs;
  append_query_param(qs, "agent", filter.agent);
  append_query_param(qs, "worktree", filter.worktree);
  append_query_param(qs, "branch", filter.branch);
  append_query_param(qs, "since", filter.since);
  append_query_param(qs, "limit", std::to_string(std::max(1, limit)));
  return "/api/telemetry/agent-traces/hotspots" + qs;
}

std::string build_agent_traces_compare_path(const AgentTracesFilter& filter,
                                            const std::string& mode,
                                            const std::string& agent_a,
                                            const std::string& agent_b,
                                            const std::string& cutoff) {
  std::string qs;
  if (mode == "before_after" && !cutoff.empty()) {
    append_query_param(qs, "cutoff", cutoff);
    append_query_param(qs, "agent", filter.agent);
  } else {
    append_query_param(qs, "agent_a", agent_a);
    append_query_param(qs, "agent_b", agent_b);
  }
  append_query_param(qs, "worktree", filter.worktree);
  append_query_param(qs, "branch", filter.branch);
  append_query_param(qs, "since", filter.since);
  return "/api/telemetry/agent-traces/compare" + qs;
}

const char* severity_tone(const std::string& severity) {
  const std::string up = to_upper_copy(severity);
  if (up == "HIGH") return "error";
  if (up == "MEDIUM") return "warn";
  if (up == "LOW") return "info";
  if (up == "CLEAN") return "ok";
  return "muted";
}

const char* event_highlight_tone(const TraceEventRow& ev) {
  if (ev.is_error || ev.max_flag_severity == "HIGH") return "error";
  if (ev.is_loop || ev.max_flag_severity == "MEDIUM") return "warn";
  if (ev.max_flag_severity == "LOW") return "info";
  return "";
}

std::string format_token_count(int64_t tokens) {
  char buf[32];
  if (tokens >= 1000000 || tokens <= -1000000) {
    std::snprintf(buf, sizeof(buf), "%.2fM", static_cast<double>(tokens) / 1000000.0);
    return buf;
  }
  if (tokens >= 1000 || tokens <= -1000) {
    std::snprintf(buf, sizeof(buf), "%.1fk", static_cast<double>(tokens) / 1000.0);
    return buf;
  }
  return std::to_string(tokens);
}

std::string format_rate_pct(double rate) {
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%.1f%%", rate * 100.0);
  return buf;
}

std::string format_step_detail(const TraceEventRow& ev) {
  std::ostringstream oss;
  oss << "Step #" << ev.seq << "  [" << ev.kind << "]  " << ev.ts << "\n";
  if (!ev.tool_name.empty()) oss << "Tool: " << ev.tool_name << "\n";
  if (!ev.target_path.empty()) oss << "Target: " << ev.target_path << "\n";
  if (!ev.command.empty()) oss << "Command: " << ev.command << "\n";
  if (ev.has_exit_code) oss << "Exit code: " << ev.exit_code << "\n";
  if (ev.lines_added != 0 || ev.lines_deleted != 0) {
    oss << "Diff: +" << ev.lines_added << " / -" << ev.lines_deleted << "\n";
  }
  if (!ev.summary.empty()) oss << "Summary: " << ev.summary << "\n";
  if (!ev.raw_ref.empty()) oss << "Source ref: " << ev.raw_ref << "\n";
  if (!ev.flags.empty()) {
    oss << "\nFlags (" << ev.flags.size() << "):\n";
    for (const auto& f : ev.flags) {
      oss << "  [" << f.severity << "] " << f.rule_id << " — " << f.title;
      if (f.resolved) oss << " (resolved)";
      oss << "\n";
      if (!f.evidence_json.empty()) oss << "    evidence: " << f.evidence_json << "\n";
    }
  }
  return oss.str();
}

std::string agent_traces_to_csv(const AgentTracesSnapshot& snap, const std::string& section) {
  std::vector<std::vector<std::string>> rows;
  if (section == "hotspots") {
    for (const auto& h : snap.hotspots) {
      std::string agents;
      for (std::size_t i = 0; i < h.agents.size(); ++i) {
        if (i > 0) agents += ";";
        agents += h.agents[i];
      }
      rows.push_back({h.target_path, std::to_string(h.touch_count), std::to_string(h.session_count),
                      std::to_string(h.lines_added), std::to_string(h.lines_deleted),
                      std::to_string(h.error_count), std::to_string(h.retry_flag_count),
                      std::to_string(h.flag_count), h.max_severity, agents});
    }
    return to_csv({"target_path", "touches", "sessions", "lines_added", "lines_deleted", "errors",
                   "retry_flags", "flags", "max_severity", "agents"},
                  rows);
  }
  for (const auto& s : snap.sessions) {
    rows.push_back({s.session_id, s.agent, s.model, s.worktree, s.branch, s.started_at, s.status,
                    std::to_string(s.total_tokens), std::to_string(s.event_count),
                    std::to_string(s.error_count), s.max_severity, std::to_string(s.total_flags)});
  }
  return to_csv({"session_id", "agent", "model", "worktree", "branch", "started_at", "status",
                 "total_tokens", "events", "errors", "max_severity", "flags"},
                rows);
}

}  // namespace rp::dashboard::telemetry
