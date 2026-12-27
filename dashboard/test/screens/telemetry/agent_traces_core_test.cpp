// Qt-free core tests for the Agent Traces tab inside Command Telemetry (AGENT-TELEMETRY-V1).

#include <cmath>
#include <iostream>
#include <string>

#include "screens/telemetry/agent_traces_model.hpp"

using rp::dashboard::json_lite::Value;
using namespace rp::dashboard::telemetry;

namespace {

int failures = 0;

void check(bool cond, const std::string& msg) {
  if (!cond) {
    std::cerr << "AGENT_TRACES_CORE FAIL: " << msg << "\n";
    ++failures;
  }
}

Value parse(const char* text) {
  Value v;
  if (!rp::dashboard::json_lite::parse(text, v)) {
    std::cerr << "AGENT_TRACES_CORE FAIL: bad JSON: " << text << "\n";
    ++failures;
  }
  return v;
}

}  // namespace

int main() {
  // --- missing DB graceful state --------------------------------------------
  {
    AgentTracesSnapshot snap;
    parse_agent_traces_sessions(
        parse(R"({"db_exists": false, "schema_ready": false, "notice": "no db yet",
                  "sessions": [], "total": 0, "agents": []})"),
        snap);
    check(snap.loaded && !snap.db_exists && !snap.schema_ready, "missing DB state parsed");
    check(snap.notice == "no db yet" && snap.sessions.empty(), "notice and empty sessions");
  }

  // --- populated sessions, events, hotspots, compare ------------------------
  {
    AgentTracesSnapshot snap;
    parse_agent_traces_sessions(
        parse(R"({"db_exists": true, "schema_ready": true, "total": 2,
                  "agents": ["claude", "codex"],
                  "sessions": [
                    {"session_id": "codex:s2", "agent": "codex", "model": "gpt-5",
                     "worktree": "~/wt/codex", "branch": "agent/codex-finish",
                     "started_at": "2026-12-27T04:00:00Z", "status": "failed",
                     "input_tokens": 2000, "output_tokens": 800, "cache_tokens": 100,
                     "total_tokens": 2900, "event_count": 3, "error_count": 2,
                     "max_severity": "HIGH",
                     "flag_counts": {"HIGH": 1, "MEDIUM": 1, "LOW": 0, "total": 2}},
                    {"session_id": "claude:s1", "agent": "claude", "model": "opus",
                     "worktree": "~/wt/claude", "branch": "agent/claude-ui",
                     "started_at": "2026-12-27T01:00:00Z", "status": "done",
                     "input_tokens": 1000, "output_tokens": 500, "cache_tokens": 200,
                     "total_tokens": 1700, "event_count": 2, "error_count": 0,
                     "max_severity": "CLEAN",
                     "flag_counts": {"HIGH": 0, "MEDIUM": 0, "LOW": 0, "total": 0}}]})"),
        snap);
    check(snap.db_exists && snap.sessions.size() == 2, "two sessions parsed");
    check(snap.sessions[0].high_flags == 1 && snap.sessions[0].total_flags == 2, "flag counts");
    check(snap.known_agents.size() == 2, "known agents parsed");

    AgentTracesFilter f;
    f.severity = "HIGH";
    check(filter_trace_sessions(snap.sessions, f).size() == 1, "filter by severity");
    f = {};
    f.branch = "claude-ui";
    check(filter_trace_sessions(snap.sessions, f).size() == 1, "filter by branch substring");
    f = {};
    f.since = "2026-12-27T03:00:00Z";
    check(filter_trace_sessions(snap.sessions, f).size() == 1, "filter by since");

    parse_agent_traces_events(
        parse(R"({"db_exists": true, "session_id": "codex:s2",
                  "flags": [{"flag_id": "f1", "session_id": "codex:s2", "event_id": "e2",
                             "rule_id": "RETRY_LOOP", "severity": "MEDIUM", "title": "Loop",
                             "evidence_json": "{\"repeats\":3}", "resolved": false}],
                  "events": [
                    {"event_id": "e1", "session_id": "codex:s2", "seq": 1,
                     "ts": "2026-12-27T04:01:00Z", "kind": "prompt", "summary": "start",
                     "is_error": false, "is_loop": false, "max_flag_severity": "CLEAN", "flags": []},
                    {"event_id": "e2", "session_id": "codex:s2", "seq": 2,
                     "ts": "2026-12-27T04:02:00Z", "kind": "shell", "tool_name": "bash",
                     "command": "cmake --build", "exit_code": 1, "lines_added": 4, "lines_deleted": 2,
                     "summary": "build failed", "is_error": true, "is_loop": true,
                     "max_flag_severity": "MEDIUM",
                     "flags": [{"flag_id": "f1", "rule_id": "RETRY_LOOP", "severity": "MEDIUM",
                                "title": "Loop", "evidence_json": "{\"repeats\":3}"}]}]})"),
        snap);
    check(snap.events.size() == 2, "two timeline events");
    check(std::string(event_highlight_tone(snap.events[0])).empty(), "clean step has no highlight");
    check(std::string(event_highlight_tone(snap.events[1])) == "error", "error step highlighted red");
    const std::string detail = format_step_detail(snap.events[1]);
    check(detail.find("cmake --build") != std::string::npos, "detail includes command");
    check(detail.find("RETRY_LOOP") != std::string::npos, "detail includes flag");

    parse_agent_traces_hotspots(
        parse(R"({"db_exists": true, "hotspots": [
          {"target_path": "src/a.cpp", "touch_count": 5, "session_count": 2,
           "lines_added": 20, "lines_deleted": 10, "churn": 30,
           "error_count": 1, "retry_flag_count": 1, "flag_count": 2,
           "max_severity": "HIGH", "agents": ["claude", "codex"]}]})"),
        snap);
    check(snap.hotspots.size() == 1 && snap.hotspots[0].churn == 30, "hotspot parsed");
    check(snap.hotspots[0].agents.size() == 2, "hotspot agents parsed");

    parse_agent_traces_compare(
        parse(R"({"db_exists": true, "mode": "before_after", "cutoff": "2026-12-27T03:00:00Z",
                  "buckets": [
                    {"key": "before", "label": "Before", "session_count": 1, "total_tokens": 1700,
                     "avg_tokens_per_session": 1700.0, "failure_rate": 0.0, "loop_rate": 0.0,
                     "flag_counts": {"HIGH": 0, "MEDIUM": 0, "LOW": 0, "total": 0},
                     "rule_counts": {"SCOPE_BREACH": 0, "SILENT_DROP": 0, "CLAIM_DIFF_MISMATCH": 0,
                                     "RETRY_LOOP": 0, "REFUSAL_OR_SKIP": 0}},
                    {"key": "after", "label": "After", "session_count": 1, "total_tokens": 2900,
                     "avg_tokens_per_session": 2900.0, "failure_rate": 0.5, "loop_rate": 1.0,
                     "flag_counts": {"HIGH": 1, "MEDIUM": 1, "LOW": 0, "total": 2},
                     "rule_counts": {"SCOPE_BREACH": 1, "SILENT_DROP": 0, "CLAIM_DIFF_MISMATCH": 0,
                                     "RETRY_LOOP": 1, "REFUSAL_OR_SKIP": 0}}],
                  "delta": {"from": "before", "to": "after", "session_count": 0,
                            "total_tokens": 1200, "failure_rate": 0.5, "loop_rate": 1.0,
                            "high_flags": 1, "total_flags": 2}})"),
        snap);
    check(snap.compare_buckets.size() == 2 && snap.compare_delta.valid, "compare buckets & delta");
    check(snap.compare_buckets[1].scope_breach_count == 1, "rule counts parsed");
    check(snap.compare_delta.total_tokens == 1200, "delta tokens");

    const std::string csv_s = agent_traces_to_csv(snap, "sessions");
    const std::string csv_h = agent_traces_to_csv(snap, "hotspots");
    check(csv_s.find("codex:s2") != std::string::npos, "sessions CSV");
    check(csv_h.find("src/a.cpp") != std::string::npos, "hotspots CSV");
  }

  // --- URL builders, tones, formatters --------------------------------------
  {
    AgentTracesFilter f;
    f.agent = "codex";
    f.severity = "high";
    f.branch = "agent/codex finish";
    const std::string sp = build_agent_traces_sessions_path(f, 50);
    check(sp == "/api/telemetry/agent-traces/sessions?agent=codex&severity=HIGH&branch=agent%2Fcodex%20finish&limit=50",
          "sessions URL query encoding: " + sp);
    const std::string ep = build_agent_traces_events_path("claude:sess/1", 200);
    check(ep == "/api/telemetry/agent-traces/sessions/claude%3Asess%2F1/events?limit=200",
          "events URL encoding: " + ep);
    const std::string cp = build_agent_traces_compare_path(f, "before_after", "", "", "2026-12-27T03:00:00Z");
    check(cp.find("cutoff=2026-12-27T03%3A00%3A00Z") != std::string::npos, "compare cutoff encoding");

    check(std::string(severity_tone("HIGH")) == "error", "HIGH -> error");
    check(std::string(severity_tone("MEDIUM")) == "warn", "MEDIUM -> warn");
    check(std::string(severity_tone("LOW")) == "info", "LOW -> info");
    check(std::string(severity_tone("CLEAN")) == "ok", "CLEAN -> ok");
    check(format_token_count(500) == "500", "small token count");
    check(format_token_count(2900) == "2.9k", "kilo token count");
    check(format_token_count(1500000) == "1.50M", "mega token count");
    check(format_rate_pct(0.125) == "12.5%", "rate pct");
  }

  if (failures == 0) std::cout << "agent_traces_core_tests: all passed\n";
  return failures == 0 ? 0 : 1;
}
