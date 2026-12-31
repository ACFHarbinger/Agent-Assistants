// Qt-free core tests for the Agent Traces tab inside Command Telemetry (AGENT-TELEMETRY-V1).

#include <cmath>
#include <iostream>
#include <string>

#include "screens/telemetry/agent_traces_classroom_model.hpp"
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
    const std::string sp_off = build_agent_traces_sessions_path(f, 50, 100);
    check(sp_off.find("offset=100") != std::string::npos, "sessions URL includes offset: " + sp_off);
    const std::string ep_off = build_agent_traces_events_path("claude:sess/1", 5000, 19789);
    check(ep_off.find("limit=5000") != std::string::npos && ep_off.find("offset=19789") != std::string::npos,
          "events URL includes last-page offset: " + ep_off);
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

  // --- v1.1: status pills, visual artifacts, pinned watch tiles & quick-open ---
  {
    AgentTracesSnapshot snap;
    parse_agent_traces_sessions(
        parse(R"({"db_exists": true, "schema_ready": true, "total": 2,
                  "agents": ["claude", "codex", "gemini"],
                  "sessions": [
                    {"session_id": "gemini:s3", "agent": "gemini", "branch": "agent/gemini-2-telemetry-v11",
                     "worktree": "~/wt/gemini-2", "started_at": "2026-12-27T07:00:00Z", "status": "done",
                     "event_count": 4, "error_count": 0, "max_severity": "CLEAN",
                     "artifact_count": 1, "latest_artifact": "~/RoguePlay-Data/screenshots/gemini-2/preview.png",
                     "latest_output": "~/RoguePlay-Data/screenshots/gemini-2/preview.png",
                     "status_pill": {"facet": "Dashboard", "state": "Captured",
                                     "label": "Dashboard | Captured", "tone": "ok"},
                     "flag_counts": {"HIGH": 0, "MEDIUM": 0, "LOW": 0, "total": 0}},
                    {"session_id": "codex:s2", "agent": "codex", "branch": "agent/codex-playtest",
                     "worktree": "~/wt/codex", "started_at": "2026-12-27T06:00:00Z", "status": "done",
                     "event_count": 3, "error_count": 0, "max_severity": "CLEAN",
                     "latest_output": "game/art/concepts/char_a.png",
                     "flag_counts": {"HIGH": 0, "MEDIUM": 0, "LOW": 0, "total": 0}}]})"),
        snap);
    check(snap.sessions[0].status_pill.label == "Dashboard | Captured", "server status pill parsed");
    check(snap.sessions[0].artifact_count == 1, "artifact count parsed");
    check(snap.sessions[1].status_pill.label == "Playtest | Verified",
          "fallback status pill computed: " + snap.sessions[1].status_pill.label);
    check(build_agent_traces_artifact_path("~/RoguePlay-Data/screenshots/a b.png") ==
              "/api/telemetry/agent-traces/artifact?path=~%2FRoguePlay-Data%2Fscreenshots%2Fa%20b.png",
          "artifact URL percent-encoded");

    parse_agent_traces_events(
        parse(R"({"db_exists": true, "session_id": "gemini:s3",
                  "artifacts": [{"path": "~/RoguePlay-Data/screenshots/gemini-2/preview.png",
                                 "display_path": "~/RoguePlay-Data/screenshots/gemini-2/preview.png",
                                 "name": "preview.png", "exists": true, "tone": "ok",
                                 "verdict": "PASS · exit 0 · Captured", "event_id": "e1", "seq": 1}],
                  "events": [{"event_id": "e1", "seq": 1, "ts": "2026-12-27T07:05:00Z",
                              "kind": "tool_result", "tool_name": "screen_capture",
                              "target_path": "~/RoguePlay-Data/screenshots/gemini-2/preview.png",
                              "exit_code": 0, "summary": "Captured", "is_error": false, "is_loop": false,
                              "max_flag_severity": "CLEAN", "flags": []}]})"),
        snap);
    check(snap.session_artifacts.size() == 1, "session artifacts parsed");
    check(snap.events[0].artifacts.size() == 1, "fallback event artifact extracted");
    check(snap.events[0].artifacts[0].tone == "ok", "event artifact tone ok");

    // Pinning caps at 2 agents and rotates oldest when a 3rd is pinned.
    std::vector<std::string> pins;
    pins = toggle_pinned_agent(pins, "gemini", 2);
    pins = toggle_pinned_agent(pins, "codex", 2);
    check(pins.size() == 2 && pins[0] == "gemini" && pins[1] == "codex", "2 agents pinned");
    pins = toggle_pinned_agent(pins, "claude", 2);
    check(pins.size() == 2 && pins[0] == "codex" && pins[1] == "claude", "3rd pin caps at 2");
    pins = toggle_pinned_agent(pins, "codex", 2);
    check(pins.size() == 1 && pins[0] == "claude", "toggle unpins existing agent");

    const auto tiles = compute_watch_tiles(snap, {"gemini", "codex"});
    check(tiles.size() == 2 && tiles[0].pill.label == "Dashboard | Captured", "watch tiles built");
    const auto qopen = resolve_quick_open_target(tiles[0]);
    check(qopen.kind == QuickOpenTarget::Kind::ArtifactPreview, "image quick-open resolves to preview");
  }

  // --- Classroom: parse fill fields, rooms, latest desk, thresholds, speech ---
  {
    AgentTracesSnapshot snap;
    parse_agent_traces_sessions(
        parse(R"({"db_exists": true, "schema_ready": true, "total": 4,
                  "sessions": [
                    {"session_id": "codex:new", "agent": "codex", "model": "gpt-6",
                     "worktree": "/repos/Project-Rogue-Play", "branch": "agent/codex",
                     "started_at": "2026-12-31T14:00:00Z", "last_event_at": "2026-12-31T14:57:00Z",
                     "event_count": 9, "max_severity": "CLEAN",
                     "latest_output": "line one\nline two\nline three",
                     "last_input_context_tokens": 1200, "context_fill": 0.25},
                    {"session_id": "codex:old", "agent": "codex", "model": "gpt-5",
                     "worktree": "/repos/Other", "branch": "agent/codex-old",
                     "started_at": "2026-12-31T10:00:00Z", "last_event_at": "2026-12-31T10:05:00Z",
                     "event_count": 2, "max_severity": "CLEAN", "latest_output": "old",
                     "context_fill": null},
                    {"session_id": "claude:s1", "agent": "claude", "model": "opus",
                     "worktree": "/repos/Project-Rogue-Play", "branch": "agent/claude",
                     "started_at": "2026-12-31T14:10:00Z", "last_event_at": "2026-12-31T14:20:00Z",
                     "event_count": 4, "max_severity": "HIGH", "latest_output": "flagged work"},
                    {"session_id": "kimi:s1", "agent": "kimi", "model": "kimi-code",
                     "worktree": "/repos/Agent-Assistants", "branch": "agent/kimi",
                     "started_at": "2026-12-31T12:00:00Z", "last_event_at": "2026-12-31T13:00:00Z",
                     "event_count": 1, "max_severity": "CLEAN", "latest_output": "quiet now",
                     "last_input_context_tokens": null, "context_fill": null}]})"),
        snap);
    check(snap.sessions.size() == 4, "classroom fixture sessions parsed");
    check(snap.sessions[0].has_context_fill && snap.sessions[0].context_fill == 0.25,
          "numeric context_fill parsed");
    check(!snap.sessions[1].has_context_fill, "null context_fill treated as absent");
    check(!snap.sessions[2].has_context_fill, "missing context_fill treated as absent");
    check(snap.sessions[0].has_last_input_context_tokens &&
              snap.sessions[0].last_input_context_tokens == 1200,
          "last_input_context_tokens parsed");
    check(!snap.sessions[3].has_last_input_context_tokens, "null last_input_context_tokens absent");
    check(snap.sessions[0].last_event_at == "2026-12-31T14:57:00Z", "last_event_at parsed");

    const auto now = parse_iso8601_utc("2026-12-31T15:00:00Z");
    check(now.has_value(), "now ISO parsed");
    check(classroom_activity_for_age(4 * 60) == ClassroomActivity::Working, "under 5 min is working");
    check(classroom_activity_for_age(kClassroomWorkingMaxAgeSec) == ClassroomActivity::Free,
          "exactly 5 min is free");
    check(classroom_activity_for_age(59 * 60) == ClassroomActivity::Free, "under 60 min is free");
    check(classroom_activity_for_age(kClassroomFreeMaxAgeSec) == ClassroomActivity::Quiet,
          "exactly 60 min is quiet");
    check(trim_classroom_speech("line one\nline two\nline three") == "line one\nline two…",
          "speech bubble trimmed to two lines");
    check(trim_classroom_speech("only one") == "only one", "single-line speech kept");
    {
      const std::string long_line =
          "This classroom speech is a single long line that must wrap onto a second "
          "line and then stop before a third visual line appears in the desk bubble.";
      const std::string wrapped = trim_classroom_speech(long_line);
      const auto first_nl = wrapped.find('\n');
      check(first_nl != std::string::npos, "long single-line speech wraps to two lines");
      check(wrapped.find('\n', first_nl == std::string::npos ? 0 : first_nl + 1) == std::string::npos,
            "long single-line speech stays at most two lines");
      check(wrapped != long_line, "long single-line speech is not kept intact");
      check(wrapped.size() < long_line.size() || wrapped.find("…") != std::string::npos,
            "overflowing single-line speech is trimmed");
    }

    const auto rooms = compute_classroom_rooms(snap, *now);
    check(rooms.size() == 2, "rooms grouped by latest-session worktree");
    check(classroom_desk_count(rooms) == 3, "one desk per agent's latest session");
    const ClassroomDesk* codex = nullptr;
    const ClassroomDesk* claude = nullptr;
    const ClassroomDesk* kimi = nullptr;
    for (const auto& room : rooms) {
      for (const auto& desk : room.desks) {
        if (desk.tile.agent == "codex") codex = &desk;
        if (desk.tile.agent == "claude") claude = &desk;
        if (desk.tile.agent == "kimi") kimi = &desk;
      }
    }
    check(codex && codex->tile.session_id == "codex:new", "codex desk uses latest session");
    check(codex && codex->activity == ClassroomActivity::Working, "codex working from last event");
    check(codex && codex->has_context_fill, "codex fill bar shown");
    check(codex && codex->speech == "line one\nline two…", "codex speech trimmed");
    check(claude && claude->flagged && claude->sprite_state == ClassroomSpriteState::Flagged,
          "flagged sprite from max_severity");
    check(claude && claude->activity == ClassroomActivity::Free, "claude free at 40 min");
    check(claude && !claude->has_context_fill, "claude fill bar hidden when field absent");
    check(kimi && kimi->activity == ClassroomActivity::Quiet, "kimi quiet after 2 hours");
    check(kimi && !kimi->has_context_fill, "kimi fill bar hidden when context_fill is null");
    check(codex && codex->sprite_key == "codex_working", "sprite key keyed by agent and state");
    check(classroom_room_title("/repos/Project-Rogue-Play") == "Project-Rogue-Play",
          "main checkout room title is the repo name");
    check(classroom_room_title("/repos/Project-Rogue-Play.worktrees/kimi") == "Project-Rogue-Play",
          "worktree sibling room title is the repo name");
    check(classroom_room_title("~/Repositories/Repo/Project-Rogue-Play") == "Project-Rogue-Play",
          "redacted home worktree room title is the repo name");
    check(classroom_room_title("Project-Rogue-Play") == "Project-Rogue-Play",
          "bare repo worktree room title is the repo name");
    check(classroom_room_title("") == "(no worktree)", "empty worktree keeps (no worktree)");
    check(classroom_room_title(
              "~/.grok/worktrees/repo-project-rogue-play/subagent-01a1b3f6-cd3d-7ea3-8ba7-100c4c6bea9c") ==
              "repo-project-rogue-play",
          "grok worktree room title is the repo folder");
    check(classroom_room_title(
              "~/.grok/worktrees/repo-project-rogue-play/subagent-01a1b3f6-cd3d-7ea3-8ba7-100c4c6bea9c/") ==
              "repo-project-rogue-play",
          "grok worktree room title ignores a trailing slash");
    check(classroom_room_title(
              "~/.grok/worktrees/repo-project-rogue-play/subagent-aaaa") ==
              classroom_room_title(
                  "~/.grok/worktrees/repo-project-rogue-play/subagent-bbbb"),
          "two grok subagents of the same repo share a room title");
    check(classroom_room_title("~/.grok/worktrees/repo-project-rogue-play/subagent-aaaa") !=
              classroom_room_title("~/.grok/worktrees/work-project-dark-star/subagent-bbbb"),
          "different grok repo folders stay distinct rooms");
    check(classroom_room_title("~/.grok/worktrees/work-project-dark-star/subagent-bbbb") ==
              "work-project-dark-star",
          "second grok repo folder titles its own room");
  }

  // --- Classroom: worktree siblings share a repo room; age uses ended_at ---
  {
    AgentTracesSnapshot snap;
    parse_agent_traces_sessions(
        parse(R"({"db_exists": true, "schema_ready": true, "total": 3,
                  "sessions": [
                    {"session_id": "codex:main", "agent": "codex",
                     "worktree": "/repos/Project-Rogue-Play",
                     "started_at": "2026-12-31T14:00:00Z", "last_event_at": "2026-12-31T14:57:00Z",
                     "max_severity": "CLEAN", "latest_output": "main checkout"},
                    {"session_id": "kimi:wt", "agent": "kimi",
                     "worktree": "/repos/Project-Rogue-Play.worktrees/kimi",
                     "started_at": "2026-12-31T14:10:00Z", "last_event_at": "2026-12-31T14:50:00Z",
                     "max_severity": "CLEAN", "latest_output": "sibling worktree"},
                    {"session_id": "gemini:ended", "agent": "gemini",
                     "worktree": "/repos/Project-Rogue-Play",
                     "started_at": "2026-12-31T10:00:00Z", "ended_at": "2026-12-31T14:50:00Z",
                     "max_severity": "CLEAN", "latest_output": "ended without last event"}]})"),
        snap);
    const auto now = parse_iso8601_utc("2026-12-31T15:00:00Z");
    check(now.has_value(), "sibling fixture now parsed");
    const auto rooms = compute_classroom_rooms(snap, *now);
    check(rooms.size() == 1, "main checkout and .worktrees sibling share one repo room");
    check(!rooms.empty() && rooms[0].title == "Project-Rogue-Play",
          "shared room titled Project-Rogue-Play");
    check(classroom_desk_count(rooms) == 3, "sibling fixture keeps one desk per agent");
    const ClassroomDesk* gemini = nullptr;
    for (const auto& room : rooms) {
      for (const auto& desk : room.desks) {
        if (desk.tile.agent == "gemini") gemini = &desk;
      }
    }
    check(gemini && gemini->age_seconds == 10 * 60, "age falls back to ended_at when last_event_at missing");
    check(gemini && gemini->activity == ClassroomActivity::Free, "ended_at age of 10 min is free");
  }

  // --- Classroom: pin-shaped latest sessions, last-page ages, mixed worktrees ---
  {
    AgentTracesSnapshot snap;
    parse_agent_traces_sessions(
        parse(R"({"db_exists": true, "schema_ready": true, "total": 4,
                  "sessions": [
                    {"session_id": "grok:latest", "agent": "grok",
                     "worktree": "Project-Rogue-Play",
                     "started_at": "", "ended_at": "2026-12-31T14:58:00Z",
                     "event_count": 24789, "max_severity": "CLEAN",
                     "latest_output": "latest grok"},
                    {"session_id": "codex:bare", "agent": "codex",
                     "worktree": "/home/user/Repositories/Repo/Project-Rogue-Play",
                     "started_at": "2026-12-31T14:00:00Z",
                     "last_event_at": "2026-12-22T00:15:55Z",
                     "ended_at": "2026-12-31T14:50:00Z",
                     "event_count": 24789, "max_severity": "CLEAN",
                     "latest_output": "codex full path"},
                    {"session_id": "antigravity:latest", "agent": "antigravity",
                     "worktree": "Project-Rogue-Play",
                     "started_at": "0001-01-01 00:00:00+00:00",
                     "ended_at": "2026-12-31T14:40:00Z",
                     "event_count": 12, "max_severity": "CLEAN",
                     "latest_output": "antigravity"},
                    {"session_id": "kimi:old", "agent": "kimi",
                     "worktree": "/repos/Project-Rogue-Play.worktrees/kimi",
                     "started_at": "2026-12-31T10:00:00Z",
                     "last_event_at": "2026-12-31T10:05:00Z",
                     "event_count": 2, "max_severity": "CLEAN",
                     "latest_output": "kimi"}]})"),
        snap);
    const auto now = parse_iso8601_utc("2026-12-31T15:00:00Z");
    check(now.has_value(), "pin-shaped fixture now parsed");
    check(classroom_session_stamp(snap.sessions[1]) == "2026-12-22T00:15:55Z",
          "last-event age wins over a later ended_at");
    check(classroom_events_fetch_offset(24789) == 19789, "long session last-page offset");
    check(classroom_events_fetch_limit(24789) == 5000, "long session uses max events page");
    check(classroom_events_fetch_offset(12) == 0, "short session keeps first events page");
    check(classroom_events_fetch_limit(12) == 1000, "short session keeps first-page limit");
    check(classroom_events_fetch_offset(18191) == 13191, "18191-event last-page offset");
    check(classroom_events_previous_offset(13191, 5000) == 8191, "empty last page walks back one window");
    check(classroom_events_previous_offset(3191, 5000) == 0, "walk-back stops at offset 0");
    const auto rooms = compute_classroom_rooms(snap, *now);
    check(rooms.size() == 1, "bare and full worktree titles share one room");
    check(!rooms.empty() && rooms[0].title == "Project-Rogue-Play",
          "mixed worktree room titled Project-Rogue-Play");
    check(classroom_desk_count(rooms) == 4, "pin-shaped fixture keeps one desk per agent");
    const ClassroomDesk* grok = nullptr;
    const ClassroomDesk* codex = nullptr;
    const ClassroomDesk* antigravity = nullptr;
    for (const auto& room : rooms) {
      for (const auto& desk : room.desks) {
        if (desk.tile.agent == "grok") grok = &desk;
        if (desk.tile.agent == "codex") codex = &desk;
        if (desk.tile.agent == "antigravity") antigravity = &desk;
      }
    }
    check(grok && grok->tile.session_id == "grok:latest", "null started_at latest session still desks");
    check(grok && grok->activity == ClassroomActivity::Working, "grok age uses ended_at");
    check(codex && codex->activity == ClassroomActivity::Quiet,
          "codex age uses last_event_at even when ended_at is later");
    check(antigravity && antigravity->tile.session_id == "antigravity:latest",
          "0001 started_at latest session still desks");
    check(antigravity && antigravity->activity == ClassroomActivity::Free,
          "antigravity age uses ended_at");
  }

  // --- Classroom: fill last_event_at from events when the session omitted it ---
  {
    AgentTracesSnapshot snap;
    parse_agent_traces_sessions(
        parse(R"({"db_exists": true, "schema_ready": true, "total": 1,
                  "sessions": [
                    {"session_id": "codex:s2", "agent": "codex",
                     "worktree": "/repos/Project-Rogue-Play",
                     "started_at": "2026-12-31T14:00:00Z", "ended_at": "2026-12-31T14:05:00Z",
                     "max_severity": "CLEAN", "latest_output": "live pin"}]})"),
        snap);
    check(snap.sessions.size() == 1 && snap.sessions[0].last_event_at.empty(),
          "live pin session starts without last_event_at");
    const auto events = parse(R"({"session_id": "codex:s2",
                  "events": [
                    {"event_id": "e1", "ts": "2026-12-31T14:10:00Z"},
                    {"event_id": "e2", "ts": "2026-12-31T14:57:00Z"},
                    {"event_id": "e3", "ts": "2026-12-31T14:40:00Z"}]})");
    check(newest_trace_event_ts(events) == "2026-12-31T14:57:00Z", "newest event ts selected");
    check(apply_events_last_event_at(snap, events), "missing last_event_at filled from events");
    check(snap.sessions[0].last_event_at == "2026-12-31T14:57:00Z",
          "session received last_event_at from newest event");
    check(!apply_events_last_event_at(snap, events), "equal last_event_at is not rewritten");
    check(snap.sessions[0].last_event_at == "2026-12-31T14:57:00Z",
          "existing last_event_at stays");
    const auto later = parse(R"({"session_id": "codex:s2",
                  "events": [{"event_id": "e4", "ts": "2026-12-31T14:59:00Z"}]})");
    check(apply_events_last_event_at(snap, later), "newer last-page event updates last_event_at");
    check(snap.sessions[0].last_event_at == "2026-12-31T14:59:00Z",
          "stale first-page last_event_at is replaced by the newer stamp");
    const auto now = parse_iso8601_utc("2026-12-31T15:00:00Z");
    const auto rooms = compute_classroom_rooms(snap, *now);
    check(!rooms.empty() && !rooms[0].desks.empty() &&
              rooms[0].desks[0].activity == ClassroomActivity::Working,
          "desk age uses last_event_at filled from events");
  }

  // --- Classroom: redacted ~/ worktree, bare repo, and full path share a room ---
  {
    AgentTracesSnapshot snap;
    parse_agent_traces_sessions(
        parse(R"({"db_exists": true, "schema_ready": true, "total": 3,
                  "sessions": [
                    {"session_id": "codex:tilde", "agent": "codex",
                     "worktree": "~/Repositories/Repo/Project-Rogue-Play",
                     "started_at": "2026-12-31T14:00:00Z",
                     "last_event_at": "2026-12-31T14:57:00Z",
                     "max_severity": "CLEAN", "latest_output": "tilde path"},
                    {"session_id": "kimi:bare", "agent": "kimi",
                     "worktree": "Project-Rogue-Play",
                     "started_at": "2026-12-31T14:10:00Z",
                     "last_event_at": "2026-12-31T14:50:00Z",
                     "max_severity": "CLEAN", "latest_output": "bare repo"},
                    {"session_id": "gemini:full", "agent": "gemini",
                     "worktree": "/home/user/Repositories/Repo/Project-Rogue-Play",
                     "started_at": "2026-12-31T14:20:00Z",
                     "last_event_at": "2026-12-31T14:40:00Z",
                     "max_severity": "CLEAN", "latest_output": "full path"}]})"),
        snap);
    const auto now = parse_iso8601_utc("2026-12-31T15:00:00Z");
    check(now.has_value(), "redacted-path fixture now parsed");
    const auto rooms = compute_classroom_rooms(snap, *now);
    check(rooms.size() == 1, "~/ bare and full worktree paths share one room");
    check(!rooms.empty() && rooms[0].title == "Project-Rogue-Play",
          "redacted home room titled Project-Rogue-Play");
    check(classroom_desk_count(rooms) == 3, "redacted-path fixture keeps one desk per agent");
  }

  // --- Classroom: empty-stamp session wins after last-event fill ---
  {
    AgentTracesSnapshot snap;
    parse_agent_traces_sessions(
        parse(R"({"db_exists": true, "schema_ready": true, "total": 2,
                  "sessions": [
                    {"session_id": "grok:dated", "agent": "grok",
                     "worktree": "Project-Rogue-Play",
                     "started_at": "2026-12-31T14:00:00Z",
                     "ended_at": "2026-12-31T14:10:00Z",
                     "event_count": 4, "max_severity": "CLEAN",
                     "latest_output": "older dated session"},
                    {"session_id": "grok:empty", "agent": "grok",
                     "worktree": "~/Repositories/Repo/Project-Rogue-Play",
                     "started_at": "", "ended_at": "",
                     "event_count": 3, "max_severity": "CLEAN",
                     "latest_output": "empty stamp newer events"}]})"),
        snap);
    const auto before = classroom_latest_session_ids(snap);
    check(before.size() == 1 && before[0] == "grok:dated",
          "dated session ranks latest while empty stamp has no last event");
    const auto dated_events = parse(R"({"session_id": "grok:dated",
                  "events": [{"event_id": "d1", "ts": "2026-12-31T14:10:00Z"}]})");
    const auto empty_events = parse(R"({"session_id": "grok:empty",
                  "events": [{"event_id": "e1", "ts": "2026-12-31T14:59:00Z"}]})");
    check(apply_events_last_event_at(snap, dated_events), "dated session filled from events");
    check(apply_events_last_event_at(snap, empty_events), "empty-stamp session filled from events");
    const auto after = classroom_latest_session_ids(snap);
    check(after.size() == 1 && after[0] == "grok:empty",
          "empty-stamp session wins after last-event fill");
    const auto now = parse_iso8601_utc("2026-12-31T15:00:00Z");
    const auto rooms = compute_classroom_rooms(snap, *now);
    check(classroom_desk_count(rooms) == 1, "one grok desk after last-event fill");
    check(!rooms.empty() && !rooms[0].desks.empty() &&
              rooms[0].desks[0].tile.session_id == "grok:empty",
          "empty-stamp latest session desks after last-event fill");
    check(!rooms.empty() && rooms[0].title == "Project-Rogue-Play",
          "empty-stamp desk still shares the redacted repo room");
  }

  if (failures == 0) std::cout << "agent_traces_core_tests: all passed\n";
  return failures == 0 ? 0 : 1;
}
