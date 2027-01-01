// ca-settings core: MCP, danger actions, diagnostics, audit, sync, workspaces and failures.

#include "ca_settings_core.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <ctime>
#include "ca_settings_core_detail.hpp"

namespace rp::dashboard::ca_settings {

using ca_overview_ops::array_at;
using ca_overview_ops::bool_at;
using ca_overview_ops::error_text;
using ca_overview_ops::format_number;
using ca_overview_ops::int_at;
using ca_overview_ops::num_at;
using ca_overview_ops::opt_bool_at;
using ca_overview_ops::opt_num_at;
using ca_overview_ops::opt_str_at;
using ca_overview_ops::parse_json;
using ca_overview_ops::query_value;
using ca_overview_ops::str_at;
using ca_overview_ops::strings_at;
using json_util::JsonArray;
using json_util::JsonObject;
using json_util::JsonValue;

using detail_ca_settings_core::trim;
using detail_ca_settings_core::dump;
using detail_ca_settings_core::text_or_null;
using detail_ca_settings_core::opt_int_at;
using detail_ca_settings_core::root_array;

namespace {

std::string plural(int64_t n, const std::string& one, const std::string& many) {
  return std::to_string(n) + " " + (n == 1 ? one : many);
}

}  // namespace

bool parse_plugins(const std::string& body, std::vector<PluginRow>& out) {
  out.clear();
  JsonValue root;
  const auto* rows = root_array(body, root);
  if (!rows) return false;
  for (const auto& value : *rows) {
    if (!value.is_object()) continue;
    PluginRow row;
    row.name = str_at(value, "name");
    row.directory = str_at(value, "directory");
    row.bundled = bool_at(value, "bundled");
    row.error = str_at(value, "error");
    row.granted = strings_at(value, "granted");
    if (const auto* manifest = value.find("manifest"); manifest && manifest->is_object()) {
      row.has_manifest = true;
      row.version = str_at(*manifest, "version");
      row.description = str_at(*manifest, "description");
      row.permissions = strings_at(*manifest, "permissions");
    }
    out.push_back(std::move(row));
  }
  return true;
}

Request set_plugin_grants(const std::string& name, const std::vector<std::string>& permissions) {
  JsonArray values;
  for (const auto& permission : permissions) values.emplace_back(permission);
  return {"PUT", std::string(kPluginsPath) + "/" + name + "/grants",
          dump({{"permissions", JsonValue(std::move(values))}})};
}

bool parse_clipper_status(const std::string& body, ClipperStatus& out) {
  JsonValue root;
  if (!parse_json(body, root) || !root.is_object()) return false;
  out.host = str_at(root, "host");
  out.path = str_at(root, "path");
  out.token = str_at(root, "token");
  out.default_port = static_cast<int>(int_at(root, "default_port", 8878));
  return !out.host.empty() && !out.path.empty() && !out.token.empty() && out.default_port > 0;
}

std::string clipper_endpoint(const ClipperStatus& status) {
  return "http://" + status.host + ":" + std::to_string(status.default_port) + status.path;
}

Request mcp_set_enabled(const std::string& family, const std::string& workspace, const std::string& key,
                        bool enabled) {
  return {"POST", "/ca/mcp/" + family + "/set-enabled",
          dump({{"workspace", JsonValue(workspace)}, {"key", JsonValue(key)}, {"enabled", JsonValue(enabled)}})};
}

Request mcp_reapply(const std::string& family, const std::string& workspace) {
  return {"POST", "/ca/mcp/" + family + "/reapply", dump({{"workspace", JsonValue(workspace)}})};
}

std::string codex_snippet_path(const std::string& workspace) {
  return "/ca/mcp/creative/codex-snippet" + query({{"workspace", workspace}});
}

std::string written_configs_notice(const std::vector<std::string>& written, bool reapply) {
  if (written.empty()) return reapply ? "No MCP configs were modified." : std::string();
  std::string list;
  for (const auto& path : written) list += (list.empty() ? "" : ", ") + shorten_path(path, 30);
  return (reapply ? "Re-applied MCP configs: " : "Updated MCP configs: ") + list;
}

bool parse_json_string(const std::string& body, std::string& out) {
  JsonValue root;
  if (!parse_json(body, root) || !root.is_string()) return false;
  out = root.as_string();
  return true;
}

// ---- Danger ------------------------------------------------------------------------------------

std::vector<DangerAction> danger_actions() {
  return {
      {"reset_workspace", "Reset Workspace Overrides", "Reset Overrides", "Confirm Reset",
       "Cancel (Keep Overrides)", false},
      {"purge_transcript", "Purge Workspace Transcript", "Purge Transcript", "Confirm Purge",
       "Cancel (Keep Transcript)", true},
      {"purge_memories", "Purge Workspace Memories", "Purge Memories", "Confirm Purge", "Cancel (Keep Memories)",
       true},
      {"purge_data", "Purge All Workspace Data", "Purge Workspace Data", "Confirm Purge", "Cancel (Keep Data)",
       true},
      {"delete_profile", "Delete Provider Profile", "Delete Profile", "Confirm Delete", "Cancel (Keep Profile)",
       true},
  };
}

std::string danger_description(const std::string& action_id, const std::string& workspace_label) {
  if (action_id == "reset_workspace") {
    return "Clears configuration-policy, retention, export/linking, default-session, and harness-profile "
           "overrides for the active workspace (" + workspace_label +
           "), reverting them to global defaults. This is recoverable: no profiles, transcripts, messages, "
           "or memories are deleted.";
  }
  if (action_id == "purge_transcript") {
    return "Permanently deletes every message recorded against " + workspace_label +
           " (all kinds and statuses). Irreversible: rows are hard-deleted, not cancelled. Memories, "
           "profiles, wakes, and other workspaces are untouched.";
  }
  if (action_id == "purge_memories") {
    return "Permanently deletes every memory recorded against " + workspace_label +
           " (all tiers, including non-stale ones, unlike retention purge, which only takes stale rows). "
           "Irreversible. Transcripts, profiles, wakes, and other workspaces are untouched.";
  }
  if (action_id == "purge_data") {
    return "Permanently deletes the transcript and memories for " + workspace_label +
           " in one action, with a single audit event naming both counts. Irreversible. Profiles, wakes, "
           "harness registrations, and other workspaces are untouched.";
  }
  return "Permanently deletes a global named provider profile. Workspaces using it fall back to no "
         "workspace default. Irreversible, though an identical profile can be re-created afterwards. An "
         "audit event records the removal.";
}

std::string danger_prompt(const std::string& action_id, const std::string& target) {
  if (action_id == "reset_workspace") {
    return "To confirm resetting overrides for " + target + ", type the workspace name below:";
  }
  if (action_id == "purge_transcript") {
    return "To confirm permanently deleting the transcript for " + target + ", type the workspace name below:";
  }
  if (action_id == "purge_memories") {
    return "To confirm permanently deleting memories for " + target + ", type the workspace name below:";
  }
  if (action_id == "purge_data") {
    return "To confirm permanently deleting all data for " + target + ", type the workspace name below:";
  }
  return "To confirm permanently deleting profile " + target + ", type the profile name below:";
}

std::string danger_mismatch(const std::string& action_id, const std::string& target) {
  const std::string what = action_id == "reset_workspace"    ? "workspace override reset"
                           : action_id == "purge_transcript" ? "transcript purge"
                           : action_id == "purge_memories"   ? "memory purge"
                           : action_id == "purge_data"       ? "workspace data purge"
                                                             : "profile deletion";
  return "Type \"" + target + "\" to confirm " + what + ".";
}

bool confirm_matches(const std::string& typed, const std::string& target) {
  return !target.empty() && trim(typed) == target;
}

Request purge_request(const std::string& action_id, const std::string& workspace) {
  const std::string verb = action_id == "purge_transcript" ? "purge-transcript"
                           : action_id == "purge_memories" ? "purge-memories"
                                                           : "purge-workspace";
  return {"POST", "/ca/settings/danger/" + verb, dump({{"workspace", JsonValue(workspace)}})};
}

std::string purge_success(const std::string& action_id, const std::string& reply_body,
                          const std::string& basename) {
  JsonValue root;
  parse_json(reply_body, root);
  if (action_id == "purge_data") {
    const int64_t messages = int_at(root, "messages");
    const int64_t memories = int_at(root, "memories");
    return "Purged " + plural(messages, "transcript message", "transcript messages") + " and " +
           plural(memories, "memory", "memories") + " for " + basename + ".";
  }
  const int64_t n = root.is_number() ? root.as_int() : 0;
  if (action_id == "purge_memories") return "Purged " + plural(n, "memory", "memories") + " for " + basename + ".";
  return "Purged " + plural(n, "transcript message", "transcript messages") + " for " + basename + ".";
}

// ---- Diagnostics -------------------------------------------------------------------------------

std::string diagnostics_payload(const EffectiveSettings& effective, const LoadStatus& load,
                                const std::string& workspace, const std::string& log_level,
                                const std::string& timestamp) {
  JsonArray harnesses;
  for (const auto& h : effective.harnesses) {
    harnesses.push_back(JsonValue(JsonObject{{"harness", JsonValue(h.harness)},
                                             {"capture_polling", JsonValue(h.capture_polling)},
                                             {"inject_permission", JsonValue(h.inject_permission)},
                                             {"has_default_profile", JsonValue(!h.default_profile.empty())}}));
  }
  const auto& o = effective.orchestration;
  const JsonObject payload = {
      {"timestamp", JsonValue(timestamp)},
      {"schema_version", JsonValue(effective.schema_version)},
      {"load_status", JsonValue(load.status.empty() ? std::string("unknown") : load.status)},
      {"active_workspace_label", workspace.empty() ? JsonValue(nullptr) : JsonValue(workspace_basename(workspace))},
      {"diagnostic_log_level", JsonValue(log_level)},
      {"profiles_count", JsonValue(static_cast<int64_t>(effective.profiles.size()))},
      {"harnesses", JsonValue(harnesses)},
      {"orchestration_policy",
       JsonValue(JsonObject{{"confirm_new_enrollment", JsonValue(o.confirm_new_enrollment)},
                            {"confirm_broadcast", JsonValue(o.confirm_broadcast)},
                            {"auto_enrollment_allowed", JsonValue(o.auto_enrollment_allowed)},
                            {"sandbox_strictness", JsonValue(o.sandbox_strictness)},
                            {"export_enabled", JsonValue(o.export_enabled)}})},
      {"storage", JsonValue(JsonObject{{"backup_retention", JsonValue(effective.backup_retention)},
                                       {"retention_days", o.retention_days ? JsonValue(*o.retention_days)
                                                                           : JsonValue(nullptr)}})},
  };
  return json_util::json_stringify(JsonValue(payload), true);
}

// ---- Audit -------------------------------------------------------------------------------------

bool parse_audit(const std::string& body, std::vector<AuditRow>& out) {
  out.clear();
  JsonValue root;
  const auto* rows = root_array(body, root);
  if (!rows) return false;
  for (const auto& e : *rows) {
    if (!e.is_object()) continue;
    AuditRow row{str_at(e, "id"), str_at(e, "path"), str_at(e, "operation"), str_at(e, "observed_at"), {}};
    JsonValue process;
    if (parse_json(str_at(e, "process_json"), process)) row.scope = str_at(process, "scope");
    out.push_back(std::move(row));
  }
  return true;
}

// ---- Sync --------------------------------------------------------------------------------------

bool parse_sync_plan(const std::string& body, SyncPlan& out) {
  out = {};
  JsonValue root;
  if (!parse_json(body, root) || !root.is_object()) return false;
  const JsonValue* plan = &root;
  if (const auto* inner = root.find("plan"); inner && inner->is_object()) plan = inner;
  out.account_connected = bool_at(*plan, "account_connected");
  out.provider = str_at(*plan, "provider");
  out.local_schema = str_at(*plan, "local_schema");
  out.replica_schema = str_at(*plan, "replica_schema");
  out.schema_warning = str_at(*plan, "schema_warning");
  out.last_verified_base = str_at(*plan, "last_verified_base");
  if (const auto* counts = plan->find("category_counts"); counts && counts->is_object()) {
    for (const auto& [name, value] : *counts->as_object()) out.category_counts.emplace_back(name, value.as_int());
  }
  out.lock_held = bool_at(*plan, "lock_held");
  out.errors = strings_at(*plan, "errors");
  return true;
}

std::vector<std::string> sync_warnings(const std::string& session_body) {
  JsonValue root;
  if (!parse_json(session_body, root)) return {};
  const auto* result = root.find("result");
  return result ? strings_at(*result, "warnings") : std::vector<std::string>{};
}

std::string sync_counts_text(const SyncPlan& plan) {
  if (plan.category_counts.empty()) return "-";
  std::string out;
  for (const auto& [name, count] : plan.category_counts) {
    out += (out.empty() ? "" : " \xC2\xB7 ") + name + ": " + std::to_string(count);
  }
  return out;
}

Request sync_start(const std::string& action) {
  return {"POST", "/ca/sync/start", dump({{"action", JsonValue(action)}})};
}

Request sync_retry() { return {"POST", "/ca/sync/retry", "{}"}; }

Request sync_cancel() { return {"POST", "/ca/sync/cancel", "{}"}; }

// ---- Header ------------------------------------------------------------------------------------

bool parse_workspaces(const std::string& body, std::vector<SavedWorkspace>& out) {
  out.clear();
  JsonValue root;
  if (!parse_json(body, root) || !root.is_array()) return false;
  for (const auto& row : *root.as_array()) {
    SavedWorkspace ws{str_at(row, "name"), str_at(row, "path")};
    if (ws.path.empty()) continue;
    if (ws.name.empty()) ws.name = workspace_basename(ws.path);
    out.push_back(std::move(ws));
  }
  return true;
}

// ---- Paths and failures ------------------------------------------------------------------------

std::string workspace_basename(const std::string& path) {
  std::string trimmed = path;
  while (!trimmed.empty() && (trimmed.back() == '/' || trimmed.back() == '\\')) trimmed.pop_back();
  const auto slash = trimmed.find_last_of("/\\");
  const std::string last = slash == std::string::npos ? trimmed : trimmed.substr(slash + 1);
  return last.empty() ? "workspace" : last;
}

std::string shorten_path(const std::string& path, size_t max) {
  if (path.size() <= max || max < 2) return path;
  return "\xE2\x80\xA6" + path.substr(path.size() - (max - 1));
}

bool is_forbidden(const CaReply& reply) { return reply.status == 403; }

std::string forbidden_banner(const CaReply& reply) {
  const std::string server = error_text(reply.body);
  return "Settings need an overseer account. Control answered 403" + (server.empty() ? "." : ": " + server + ".");
}

}  // namespace rp::dashboard::ca_settings
