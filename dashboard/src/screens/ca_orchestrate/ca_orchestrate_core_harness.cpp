// Orchestrate core: harness sessions and llama.cpp jobs.

#include "screens/ca_orchestrate/ca_orchestrate_core.hpp"

#include <algorithm>
#include <cctype>
#include "screens/ca_orchestrate/ca_orchestrate_core_detail.hpp"

namespace rp::dashboard::ca_orchestrate {

namespace ov = ca_overview_ops;
using json_util::JsonArray;
using json_util::JsonObject;
using json_util::JsonValue;

using detail_ca_orchestrate_core::is_blank;
using detail_ca_orchestrate_core::trimmed;

// ---- Harness sessions ------------------------------------------------------------------

bool parse_harness_sessions(const std::string& body, std::vector<HarnessSession>& out,
                            std::string* error) {
  JsonValue value;
  if (!ov::parse_json(body, value) || !value.is_array()) {
    if (error) *error = "harness sessions: the reply is not a JSON array";
    return false;
  }
  out.clear();
  for (const JsonValue& item : *value.as_array()) {
    if (!item.is_object()) continue;
    HarnessSession s;
    s.harness = ov::str_at(item, "harness");
    s.workspace = ov::str_at(item, "workspace");
    s.disk_session_id = ov::str_at(item, "disk_session_id");
    s.mode = ov::str_at(item, "mode");
    s.state = ov::str_at(item, "state");
    s.registered_at = ov::str_at(item, "registered_at");
    if (const auto pid = ov::opt_num_at(item, "managed_pid")) s.managed_pid = static_cast<int64_t>(*pid);
    s.pid_alive = ov::opt_bool_at(item, "pid_alive");
    out.push_back(std::move(s));
  }
  return true;
}

std::vector<HarnessSession> sessions_for(const std::vector<HarnessSession>& rows,
                                         const std::string& workspace) {
  if (workspace.empty()) return rows;
  std::vector<HarnessSession> out;
  for (const auto& row : rows) {
    if (row.workspace == workspace) out.push_back(row);
  }
  return out;
}

const std::vector<std::string>& managed_harnesses() {
  static const std::vector<std::string> list = {"grok", "chat", "claude", "gemini",
                                                "muse", "cursor", "qwen", "kimi"};
  return list;
}

std::string check_managed_start(const std::string& harness, const std::string& workspace,
                                const std::string& disk_id) {
  if (workspace.empty() || workspace[0] != '/') {
    return "Set an absolute Workspace Root before registering a harness.";
  }
  if (harness == "grok") {
    return "Grok delivery needs a real leader session, not a fabricated thread id. "
           "Connect Grok from its leader session instead.";
  }
  static const std::vector<std::string> mints_own = {"claude", "cursor", "gemini", "qwen", "kimi"};
  const bool own = std::find(mints_own.begin(), mints_own.end(), harness) != mints_own.end();
  if (!own && is_blank(disk_id)) {
    if (harness == "muse") return "Start managed needs a real Muse session UUID. Do not invent a placeholder.";
    return "Start managed needs a real " + harness +
           " thread / conversation / disk session id. Do not invent a placeholder.";
  }
  return {};
}

std::string managed_start_body(const std::string& harness, const std::string& workspace,
                               const std::string& disk_id) {
  std::string id = trimmed(disk_id);
  if (id.empty()) id = harness == "claude" ? "channel" : "new-session";
  return json_util::json_stringify(JsonValue(JsonObject{
      {"harness", JsonValue(harness)},
      {"workspace", JsonValue(workspace)},
      {"disk_session_id", JsonValue(id)},
      {"prompt", JsonValue("Agent-Assistants managed session")},
  }));
}

std::string managed_stop_body(const std::string& harness, const std::string& workspace) {
  return json_util::json_stringify(
      JsonValue(JsonObject{{"harness", JsonValue(harness)}, {"workspace", JsonValue(workspace)}}));
}

HarnessOutcome parse_start_outcome(const std::string& body) {
  HarnessOutcome out;
  JsonValue value;
  if (!ov::parse_json(body, value)) return out;
  if (const JsonValue* start = value.find("start"); start && start->is_object()) {
    out.started = ov::str_at(*start, "status") == "started";
    out.detail = ov::str_at(*start, "detail");
  }
  return out;
}

HarnessOutcome parse_stop_outcome(const std::string& body) {
  HarnessOutcome out;
  JsonValue value;
  if (!ov::parse_json(body, value)) return out;
  out.detail = ov::str_at(value, "detail");
  return out;
}

// ---- llama.cpp jobs --------------------------------------------------------------------

bool parse_llama_jobs(const std::string& body, std::vector<LlamaJob>& out, std::string* error) {
  JsonValue value;
  if (!ov::parse_json(body, value) || !value.is_array()) {
    if (error) *error = "llama.cpp jobs: the reply is not a JSON array";
    return false;
  }
  out.clear();
  for (const JsonValue& item : *value.as_array()) {
    if (!item.is_object()) continue;
    LlamaJob job;
    job.session_id = ov::str_at(item, "sessionId", ov::str_at(item, "session_id"));
    job.base_url = ov::str_at(item, "baseUrl", ov::str_at(item, "base_url"));
    if (const auto pid = ov::opt_num_at(item, "pid")) job.pid = static_cast<int64_t>(*pid);
    job.running = ov::bool_at(item, "running");
    auto code = ov::opt_num_at(item, "exitCode");
    if (!code) code = ov::opt_num_at(item, "exit_code");
    if (code) job.exit_code = static_cast<int64_t>(*code);
    job.log = ov::str_at(item, "log");
    out.push_back(std::move(job));
  }
  return true;
}

std::optional<int> parse_port(const std::string& text) {
  const std::string t = trimmed(text);
  if (t.empty() || t.size() > 5) return std::nullopt;
  if (!std::all_of(t.begin(), t.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) {
    return std::nullopt;
  }
  const int port = std::stoi(t);
  if (port < 1 || port > 65535) return std::nullopt;
  return port;
}

std::string llama_stop_body(const std::string& session_id) {
  return json_util::json_stringify(JsonValue(JsonObject{{"session_id", JsonValue(session_id)}}));
}

std::string log_tail(const std::string& log, int lines) {
  if (lines <= 0 || log.empty()) return {};
  size_t end = log.size();
  while (end > 0 && log[end - 1] == '\n') --end;
  size_t pos = end;
  int seen = 0;
  while (pos > 0) {
    if (log[pos - 1] == '\n' && ++seen == lines) break;
    --pos;
  }
  return log.substr(pos, end - pos);
}

}  // namespace rp::dashboard::ca_orchestrate
