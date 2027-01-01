#include "ca_settings_core.hpp"
#include "ca_settings_core_detail.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <ctime>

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

// ---- Tabs ------------------------------------------------------------------------------------

std::vector<SettingsTab> settings_tabs() {
  return {
      {"general", "General", "App-wide defaults, such as which workspace opens on launch.", false},
      {"workspace", "Workspace & sessions", "Global default vs. this workspace's default chat session.", false},
      {"agents", "Agents & harnesses", "Team profiles, named provider profiles, and per-harness settings.", false},
      {"creative", "Creative Tools",
       "Expose local creative app MCP bridges (Blender, Krita, Godot, etc.) to coding agents.", false},
      {"external_mcp", "External MCP",
       "External MCP server registry (Perplexity API, Perplexity Web) with launcher status and auth hints.", false},
      {"plugins", "Plugins & clipper", "Per-plugin permission grants and the local web-clipper connection.", false},
      {"credentials", "Credentials",
       "Store API keys and tokens in the system keychain. Values are write-only and never displayed.", false},
      {"sync", "Sync", "Owner-started cloud Drive preview and lock. Snapshot transfer is S5.", false},
      {"orchestration", "Orchestration", "Task/wake confirmation, auto-enrollment, budgets, tool/sandbox policy.", false},
      {"memory", "Memory & storage", "Retention, export, and settings-backup policy.", false},
      {"diagnostics", "Diagnostics", "Log level, configuration health, redacted diagnostics export.", false},
      {"dashboard", "Dashboard", "This dashboard's own preferences: theme, text size and panels.", false},
      {"danger", "Danger zone", "Confirmed reset, removal, and purge operations.", true},
  };
}

std::string query(const std::vector<std::pair<std::string, std::string>>& params) {
  std::string out;
  for (const auto& [key, value] : params) {
    out += out.empty() ? "?" : "&";
    out += key + "=" + query_value(value);
  }
  return out;
}

// ---- Effective settings ------------------------------------------------------------------------

bool Orchestration::is_override(const std::string& field) const {
  const auto it = status.find(field);
  return it != status.end() && it->second == "override";
}

bool Orchestration::flag(const std::string& field) const {
  if (field == "confirm_new_enrollment") return confirm_new_enrollment;
  if (field == "confirm_broadcast") return confirm_broadcast;
  if (field == "auto_enrollment_allowed") return auto_enrollment_allowed;
  if (field == "export_enabled") return export_enabled;
  if (field == "memory_recall_enabled") return memory_recall_enabled;
  if (field == "allow_metered_quota_probes") return allow_metered_quota_probes;
  if (field == "quota_auto_refresh_enabled") return quota_auto_refresh_enabled;
  return false;
}

namespace {

ProfileSnapshot profile_from(const JsonValue& p) {
  return {str_at(p, "name"), str_at(p, "provider"), str_at(p, "model"), str_at(p, "base_url"),
          str_at(p, "secret_source"), str_at(p, "secret_badge")};
}

HarnessRow harness_from(const JsonValue& h) {
  HarnessRow row;
  row.harness = str_at(h, "harness");
  row.executable = str_at(h, "executable");
  row.workdir = opt_str_at(h, "workdir");
  row.capture_polling = bool_at(h, "capture_polling");
  row.inject_permission = bool_at(h, "inject_permission");
  row.default_profile = str_at(h, "default_profile");
  row.default_profile_status = str_at(h, "default_profile_status", "inherited");
  row.default_profile_badge = str_at(h, "default_profile_badge");
  row.selected_model = str_at(h, "selected_model");
  row.selected_model_status = str_at(h, "selected_model_status");
  row.selected_effort = str_at(h, "selected_effort");
  row.selected_effort_status = str_at(h, "selected_effort_status");
  return row;
}

Orchestration orchestration_from(const JsonValue& o) {
  Orchestration out;
  out.confirm_new_enrollment = bool_at(o, "confirm_new_enrollment", true);
  out.confirm_broadcast = bool_at(o, "confirm_broadcast", true);
  out.auto_enrollment_allowed = bool_at(o, "auto_enrollment_allowed", true);
  out.export_enabled = bool_at(o, "export_enabled", true);
  out.memory_recall_enabled = bool_at(o, "memory_recall_enabled", true);
  out.allow_metered_quota_probes = bool_at(o, "allow_metered_quota_probes", true);
  out.quota_auto_refresh_enabled = bool_at(o, "quota_auto_refresh_enabled", false);
  out.sandbox_strictness = str_at(o, "sandbox_strictness", "standard");
  out.retention_days = opt_int_at(o, "retention_days");
  out.memory_recall_limit = int_at(o, "memory_recall_limit", 5);
  out.quota_auto_refresh_interval_secs = int_at(o, "quota_auto_refresh_interval_secs", 300);
  if (const auto* object = o.as_object()) {
    for (const auto& [key, value] : *object) {
      const std::string suffix = "_status";
      if (key.size() > suffix.size() && key.compare(key.size() - suffix.size(), suffix.size(), suffix) == 0 &&
          value.is_string()) {
        out.status[key.substr(0, key.size() - suffix.size())] = value.as_string();
      }
    }
  }
  return out;
}

}  // namespace

bool parse_effective(const std::string& body, EffectiveSettings& out) {
  out = {};
  JsonValue root;
  if (!parse_json(body, root) || !root.is_object()) return false;
  out.schema_version = int_at(root, "schema_version");
  out.workspace = str_at(root, "workspace");
  out.backup_retention = int_at(root, "backup_retention", 3);
  out.backup_retention_status = str_at(root, "backup_retention_status", "inherited");
  out.default_workspace = str_at(root, "default_workspace");
  out.default_workspace_status = str_at(root, "default_workspace_status", "inherited");
  out.default_session = str_at(root, "default_session");
  out.default_session_status = str_at(root, "default_session_status", "inherited");
  for (const auto& p : array_at(root, "profiles")) {
    if (p.is_object()) out.profiles.push_back(profile_from(p));
  }
  for (const auto& h : array_at(root, "harnesses")) {
    if (h.is_object()) out.harnesses.push_back(harness_from(h));
  }
  if (const auto* o = root.find("orchestration"); o && o->is_object()) {
    out.orchestration = orchestration_from(*o);
  }
  return true;
}

bool parse_profiles(const std::string& body, std::vector<ProfileSnapshot>& out) {
  out.clear();
  JsonValue root;
  const auto* rows = root_array(body, root);
  if (!rows) return false;
  for (const auto& p : *rows) {
    if (p.is_object()) out.push_back(profile_from(p));
  }
  return true;
}

bool parse_harnesses(const std::string& body, std::vector<HarnessRow>& out) {
  out.clear();
  JsonValue root;
  const auto* rows = root_array(body, root);
  if (!rows) return false;
  for (const auto& h : *rows) {
    if (h.is_object()) out.push_back(harness_from(h));
  }
  return true;
}

bool parse_harness(const std::string& body, HarnessRow& out) {
  JsonValue root;
  if (!parse_json(body, root) || !root.is_object()) return false;
  out = harness_from(root);
  return true;
}

std::string status_pill_text(const std::string& status) {
  return status == "override" ? "Workspace Override" : "Inherited";
}

// ---- Load status -----------------------------------------------------------------------------

bool parse_load_status(const std::string& body, LoadStatus& out) {
  out = {};
  JsonValue root;
  if (!parse_json(body, root) || !root.is_object()) return false;
  out.status = str_at(root, "status");
  out.reason = str_at(root, "reason");
  return !out.status.empty();
}

bool load_status_degraded(const LoadStatus& status) {
  return status.status == "invalid" || status.status == "unreadable";
}

std::string load_status_banner(const LoadStatus& status) {
  if (!load_status_degraded(status)) return {};
  return "Settings file could not be read, so control is using safe defaults. " + status.reason;
}

// ---- Settings routes ---------------------------------------------------------------------------

std::string effective_path(const std::string& workspace) {
  return "/ca/settings/effective" + (workspace.empty() ? std::string() : query({{"workspace", workspace}}));
}

std::string harnesses_path(const std::string& workspace) {
  return "/ca/settings/harnesses" + (workspace.empty() ? std::string() : query({{"workspace", workspace}}));
}

Request update_backup_retention(const std::string& workspace, int64_t retention) {
  return {"PATCH", "/ca/settings",
          dump({{"workspace", text_or_null(workspace)},
                {"patch", JsonValue(JsonObject{{"backup_retention", JsonValue(retention)}})}})};
}

Request reset_field(const std::string& workspace, const std::string& field) {
  return {"POST", "/ca/settings/reset-field",
          dump({{"workspace", JsonValue(workspace)}, {"field", JsonValue(field)}})};
}

Request set_default_workspace(const std::string& path) {
  return {"PUT", "/ca/settings/default-workspace", dump({{"workspace", text_or_null(path)}})};
}

Request set_default_session(const std::string& workspace, const std::string& session) {
  return {"PUT", "/ca/settings/default-session",
          dump({{"workspace", text_or_null(workspace)}, {"session", text_or_null(session)}})};
}

std::vector<std::string> workspace_reset_fields() {
  return {"backup_retention", "default_session",   "confirm_new_enrollment",
          "confirm_broadcast", "auto_enrollment_allowed", "sandbox_strictness",
          "retention_days",    "export_enabled",    "link_suggestion_mode"};
}

// ---- Profiles ----------------------------------------------------------------------------------

std::vector<ProviderOption> provider_options() {
  return {{"claude", "Claude Code"},  {"codex", "Codex / OpenAI"}, {"gemini", "Gemini / Antigravity"},
          {"grok", "Grok"},           {"opencode", "OpenCode"},    {"deepseek", "DeepSeek"},
          {"vibe", "Mistral Vibe"},   {"qwen", "Qwen Code"},       {"kimi", "Kimi"},
          {"custom", "Custom Provider"}};
}

std::string default_secret_env(const std::string& provider) {
  static const std::map<std::string, std::string> kEnv = {
      {"claude", "ANTHROPIC_API_KEY"}, {"codex", "OPENAI_API_KEY"},     {"gemini", "GEMINI_API_KEY"},
      {"grok", "XAI_API_KEY"},         {"opencode", "OPENCODE_API_KEY"}, {"deepseek", "DEEPSEEK_API_KEY"}};
  const auto it = kEnv.find(provider);
  return it == kEnv.end() ? std::string() : it->second;
}

bool upsert_profile(const ProfileDraft& draft, Request& out, std::string& error) {
  const std::string name = trim(draft.name);
  if (name.empty()) {
    error = "Profile name is required.";
    return false;
  }
  JsonObject secret;
  if (draft.secret_kind == "env_var") {
    const std::string var = trim(draft.secret_param);
    if (var.empty()) {
      error = "Environment variable name is required (e.g. ANTHROPIC_API_KEY).";
      return false;
    }
    secret = {{"kind", JsonValue("env_var")}, {"name", JsonValue(var)}};
  } else if (draft.secret_kind == "keychain") {
    const std::string id = trim(draft.secret_param);
    if (id.empty()) {
      error = "Keychain identifier is required.";
      return false;
    }
    secret = {{"kind", JsonValue("keychain")}, {"id", JsonValue(id)}};
  } else {
    secret = {{"kind", JsonValue("provider_login")}};
  }
  const JsonObject profile = {{"name", JsonValue(name)},
                              {"provider", JsonValue(draft.provider)},
                              {"model", text_or_null(trim(draft.model))},
                              {"base_url", text_or_null(trim(draft.base_url))},
                              {"secret", JsonValue(secret)}};
  out = {"POST", kProfilesPath, dump({{"profile", JsonValue(profile)}})};
  error.clear();
  return true;
}

Request rename_profile(const std::string& from, const std::string& to) {
  return {"POST", "/ca/settings/profiles/rename", dump({{"from", JsonValue(from)}, {"to", JsonValue(to)}})};
}

Request remove_profile(const std::string& name) {
  return {"DELETE", std::string(kProfilesPath) + query({{"name", name}}), {}};
}

// ---- Harnesses ---------------------------------------------------------------------------------

std::string harness_title(const std::string& harness) {
  if (harness == "chat") return "Codex / OpenAI";
  if (harness == "muse") return "Muse Code";
  if (harness == "cursor") return "Cursor Agent";
  return harness;
}

std::vector<std::string> profile_choices(const std::vector<ProfileSnapshot>& profiles,
                                         const std::string& harness) {
  std::vector<std::string> out;
  for (const auto& p : profiles) {
    if (p.provider == harness || p.provider == "custom") out.push_back(p.name);
  }
  return out;
}

bool parse_catalogs(const std::string& body, std::map<std::string, HarnessCatalog>& out) {
  out.clear();
  JsonValue root;
  if (!parse_json(body, root) || !root.is_object()) return false;
  for (const auto& [key, value] : *root.as_object()) {
    if (!value.is_object()) continue;
    out[key] = {strings_at(value, "models"), strings_at(value, "effort_options")};
  }
  return true;
}

Request toggle_harness_field(const HarnessRow& row, const std::string& field) {
  const bool capture = field == "capture_polling" ? !row.capture_polling : row.capture_polling;
  const bool inject = field == "inject_permission" ? !row.inject_permission : row.inject_permission;
  const JsonObject settings = {{"harness", JsonValue(row.harness)},
                               {"executable", JsonValue(row.executable)},
                               {"workdir", row.workdir ? JsonValue(*row.workdir) : JsonValue(nullptr)},
                               {"capture_polling", JsonValue(capture)},
                               {"inject_permission", JsonValue(inject)}};
  return {"PUT", "/ca/settings/harnesses", dump({{"settings", JsonValue(settings)}})};
}

Request select_workspace_profile(const std::string& workspace, const std::string& harness,
                                 const std::string& profile) {
  if (profile.empty()) {
    return {"DELETE", "/ca/settings/workspace-default-profile" +
                          query({{"workspace", workspace}, {"harness", harness}}),
            {}};
  }
  return {"PUT", "/ca/settings/workspace-default-profile",
          dump({{"workspace", JsonValue(workspace)}, {"harness", JsonValue(harness)},
                {"profile", JsonValue(profile)}})};
}

Request select_harness_value(const std::string& workspace, const std::string& harness,
                             const std::string& key, const std::string& value) {
  if (workspace.empty()) {
    return {"PUT", "/ca/settings/harness-models/" + key,
            dump({{"harness", JsonValue(harness)}, {key, text_or_null(value)}})};
  }
  return {"PUT", "/ca/settings/harness-models/workspace-" + key,
          dump({{"workspace", JsonValue(workspace)}, {"harness", JsonValue(harness)}, {key, JsonValue(value)}})};
}

Request reset_workspace_harness_value(const std::string& workspace, const std::string& harness,
                                      const std::string& key) {
  return {"DELETE", "/ca/settings/harness-models/workspace-" + key +
                        query({{"workspace", workspace}, {"harness", harness}}),
          {}};
}

}  // namespace rp::dashboard::ca_settings
