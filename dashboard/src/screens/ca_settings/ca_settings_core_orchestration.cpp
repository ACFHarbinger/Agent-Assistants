// ca-settings core: orchestration, credentials, team profiles and roles.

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

std::string lower(std::string text) {
  for (auto& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return text;
}

// A positive whole number in `text` (digits only, as Number.isInteger(Number(text)) && > 0 for
// the inputs a number box allows); std::nullopt otherwise.
std::optional<int64_t> positive_whole(const std::string& text) {
  const std::string t = trim(text);
  if (t.empty() || t.size() > 18) return std::nullopt;
  int64_t value = 0;
  for (char c : t) {
    if (c < '0' || c > '9') return std::nullopt;
    value = value * 10 + (c - '0');
  }
  if (value <= 0) return std::nullopt;
  return value;
}

}  // namespace

// ---- Orchestration -----------------------------------------------------------------------------

std::vector<ToggleSpec> orchestration_toggles() {
  return {
      {"memory_recall_enabled", "Memory auto-recall (RAG injection)",
       "Hybrid-search the hub store on task prompt text and inject top-K scored memories into the "
       "model system prompt.",
       true},
      {"confirm_new_enrollment", "Confirm new enrollment",
       "Confirm before a wake enrolls a not-yet-team-member identity.", true},
      {"confirm_broadcast", "Confirm broadcasts", "Confirm before an all/team broadcast send.", true},
      {"auto_enrollment_allowed", "Allow auto-enrollment",
       "Whether a wake may enroll a brand-new harness identity at all. When off, a wake to an "
       "unknown identity is refused rather than silently enrolling it.",
       true},
      {"export_enabled", "Allow non-destructive export", "Whether Markdown export actions are available.", true},
      {"allow_metered_quota_probes", "Allow metered usage probes",
       "A few harnesses (Antigravity CLI, OpenCode Go, Muse) expose no free usage endpoint, so checking "
       "their quota costs a model turn. Off shows those as unavailable instead of spending tokens. "
       "Global only.",
       false},
      {"quota_auto_refresh_enabled", "Background usage auto-refresh",
       "Periodically refresh provider usage meters in the background. Off by default to avoid "
       "spending tokens on metered providers unattended. Global only.",
       false},
  };
}

std::vector<std::string> sandbox_levels() { return {"strict", "standard", "permissive"}; }

Request update_orchestration(const std::string& workspace, const std::string& field, const JsonValue& value) {
  return {"PATCH", "/ca/settings/orchestration",
          dump({{"workspace", text_or_null(workspace)}, {"patch", JsonValue(JsonObject{{field, value}})}})};
}

int64_t clamp_memory_recall_limit(double value) {
  if (!std::isfinite(value)) return 1;
  return std::clamp<int64_t>(static_cast<int64_t>(std::floor(value)), 1, 20);
}

int64_t clamp_quota_interval(double value) {
  if (!std::isfinite(value)) return 30;
  return std::clamp<int64_t>(static_cast<int64_t>(std::floor(value)), 30, 3600);
}

bool set_retention_days(const std::string& workspace, const std::string& text, Request& out,
                        std::string& error) {
  const std::string trimmed = trim(text);
  std::optional<int64_t> days;
  if (!trimmed.empty()) {
    days = positive_whole(trimmed);
    if (!days) {
      error = "Retention days must be empty (indefinite) or a positive whole number.";
      return false;
    }
  }
  if (!workspace.empty() && !days) {
    error = "A workspace override needs a concrete day count. Use Reset to Global to clear it.";
    return false;
  }
  out = {"PUT", "/ca/settings/retention-days",
         dump({{"workspace", text_or_null(workspace)}, {"days", days ? JsonValue(*days) : JsonValue(nullptr)}})};
  error.clear();
  return true;
}

bool parse_standing_policy(const std::string& body, StandingPolicy& out) {
  JsonValue root;
  if (!parse_json(body, root) || !root.is_object()) return false;
  out.confirm_wakes = bool_at(root, "confirm_wakes", true);
  out.allow_auto_wake = bool_at(root, "allow_auto_wake", true);
  return true;
}

Request set_confirm_wakes(bool value) {
  return {"PUT", "/ca/settings/standing-policy/confirm-wakes", dump({{"value", JsonValue(value)}})};
}

Request set_allow_auto_wake(bool value) {
  return {"PUT", "/ca/settings/standing-policy/allow-auto-wake", dump({{"value", JsonValue(value)}})};
}

bool parse_budgets(const std::string& body, std::vector<BudgetStatus>& out) {
  out.clear();
  JsonValue root;
  const auto* rows = root_array(body, root);
  if (!rows) return false;
  for (const auto& b : *rows) {
    if (!b.is_object()) continue;
    out.push_back({str_at(b, "agent_id"), num_at(b, "limit_units"), num_at(b, "spent_units"),
                   bool_at(b, "paused"), str_at(b, "updated_at")});
  }
  return true;
}

bool set_agent_budget(const std::string& agent_id, const std::string& limit_text, Request& out,
                      std::string& error) {
  const std::string agent = trim(agent_id);
  const std::string text = trim(limit_text);
  double limit = 0;
  bool ok = !agent.empty() && !text.empty();
  if (ok) {
    size_t used = 0;
    try {
      limit = std::stod(text, &used);
    } catch (...) {
      ok = false;
    }
    ok = ok && used == text.size() && std::isfinite(limit) && limit > 0;
  }
  if (!ok) {
    error = "Budget needs an agent id and a limit greater than 0.";
    return false;
  }
  out = {"PUT", kAgentBudgetsPath, dump({{"agent_id", JsonValue(agent)}, {"limit_units", JsonValue(limit)}})};
  error.clear();
  return true;
}

std::string budget_text(const BudgetStatus& budget) {
  return format_number(budget.spent_units, 6) + " / " + format_number(budget.limit_units, 6) + " units";
}

// ---- Credentials -------------------------------------------------------------------------------

bool parse_credential_fields(const std::string& body, std::vector<CredentialField>& out) {
  out.clear();
  JsonValue root;
  const auto* rows = root_array(body, root);
  if (!rows) return false;
  for (const auto& f : *rows) {
    if (!f.is_object()) continue;
    out.push_back({str_at(f, "id"), str_at(f, "displayName"), str_at(f, "ownerKind"), str_at(f, "ownerKey"),
                   str_at(f, "envVar"), bool_at(f, "secret"), str_at(f, "scope"), str_at(f, "docsUrl"),
                   str_at(f, "notes")});
  }
  return true;
}

bool parse_secret_status(const std::string& body, SecretStatus& out) {
  out = {};
  JsonValue root;
  if (!parse_json(body, root) || !root.is_object()) return false;
  out.key = str_at(root, "key");
  out.source = str_at(root, "source", "none");
  out.is_set = bool_at(root, "isSet");
  out.updated_at = opt_int_at(root, "updatedAt");
  return true;
}

std::string credential_status_path(const std::string& field_id) {
  return "/ca/settings/credentials/status" + query({{"field_id", field_id}});
}

Request credential_set(const std::string& field_id, const std::string& value) {
  return {"POST", "/ca/settings/credentials/set",
          dump({{"field_id", JsonValue(field_id)}, {"value", JsonValue(value)}})};
}

Request credential_clear(const std::string& field_id) {
  return {"POST", "/ca/settings/credentials/clear", dump({{"field_id", JsonValue(field_id)}})};
}

std::string secret_source_label(const SecretStatus& status) {
  if (!status.is_set) return "Not Set";
  if (status.source == "keychain") return "Keychain";
  if (status.source == "file") return "File";
  if (status.source == "env_var") return "Env Var";
  return "Not Set";
}

Tone secret_source_tone(const SecretStatus& status) {
  if (!status.is_set) return Tone::kMuted;
  return status.source == "env_var" ? Tone::kWarn : Tone::kOk;
}

std::string format_updated_at(std::optional<int64_t> epoch_seconds) {
  if (!epoch_seconds || *epoch_seconds <= 0) return {};
  const std::time_t t = static_cast<std::time_t>(*epoch_seconds);
  std::tm tm{};
  if (!gmtime_r(&t, &tm)) return {};
  char buf[32];
  std::strftime(buf, sizeof(buf), "%Y-%m-%d", &tm);
  return std::string("Last saved ") + buf;
}

std::vector<CredentialGroup> group_credential_fields(const std::vector<CredentialField>& fields) {
  const std::vector<std::pair<std::string, std::string>> order = {
      {"provider", "Providers"}, {"harness", "Harnesses"}, {"tool", "Tools"}, {"mcp", "MCP Servers"}};
  std::vector<CredentialGroup> out;
  for (const auto& [kind, label] : order) {
    CredentialGroup group{kind, label, {}};
    for (const auto& f : fields) {
      if (f.owner_kind == kind) group.fields.push_back(f);
    }
    if (!group.fields.empty()) out.push_back(std::move(group));
  }
  return out;
}

bool parse_linked_accounts(const std::string& body, std::vector<LinkedAccount>& out) {
  out.clear();
  JsonValue root;
  const auto* rows = root_array(body, root);
  if (!rows) return false;
  for (const auto& a : *rows) {
    if (!a.is_object()) continue;
    out.push_back({str_at(a, "provider"), str_at(a, "externalLabel"), str_at(a, "connectionKind"),
                   bool_at(a, "isLinked"), opt_int_at(a, "linkedAt"), str_at(a, "source")});
  }
  return true;
}

std::string account_display_name(const std::string& provider) {
  static const std::map<std::string, std::string> kNames = {{"openai", "ChatGPT / OpenAI"},
                                                            {"anthropic", "Claude (Anthropic)"},
                                                            {"google", "Google / Gemini"},
                                                            {"deepseek", "DeepSeek"}};
  const auto it = kNames.find(provider);
  return it == kNames.end() ? provider : it->second;
}

Request link_account(const std::string& provider, const std::string& label) {
  return {"POST", "/ca/settings/credentials/accounts/link-cli",
          dump({{"provider", JsonValue(provider)}, {"external_label", text_or_null(trim(label))}})};
}

Request unlink_account(const std::string& provider) {
  return {"POST", "/ca/settings/credentials/accounts/unlink", dump({{"provider", JsonValue(provider)}})};
}

// ---- Team profiles and roles -------------------------------------------------------------------

bool parse_agents(const std::string& body, std::vector<AgentRow>& out) {
  out.clear();
  JsonValue root;
  const auto* rows = root_array(body, root);
  if (!rows) return false;
  for (const auto& a : *rows) {
    if (!a.is_object()) continue;
    out.push_back({str_at(a, "id"), str_at(a, "display_name"), str_at(a, "role"), bool_at(a, "team_member")});
  }
  return true;
}

std::string display_name_error(const std::vector<AgentRow>& agents, const std::string& agent_id,
                               const std::string& name) {
  const std::string trimmed = trim(name);
  if (trimmed.empty()) return "Display name cannot be empty.";
  if (trimmed.size() > 64) return "Display name cannot exceed 64 characters.";
  for (const auto& a : agents) {
    if (a.id != agent_id && lower(a.display_name) == lower(trimmed)) {
      return "Display name \"" + trimmed + "\" is already in use by @" + a.id + ".";
    }
  }
  return {};
}

Request set_display_name(const std::string& agent_id, const std::string& name) {
  return {"PATCH", "/ca/agents/display-name",
          dump({{"agent_id", JsonValue(agent_id)}, {"display_name", JsonValue(trim(name))}})};
}

std::string team_role_error(const std::string& role) {
  return trim(role).size() > 64 ? "Role cannot exceed 64 characters" : std::string();
}

Request set_team_role(const std::string& agent_id, const std::string& role) {
  return {"PATCH", "/ca/agents/role", dump({{"agent_id", JsonValue(agent_id)}, {"role", text_or_null(trim(role))}})};
}

std::vector<ProviderOption> team_role_presets() {
  return {{"lead", "Team Lead"}, {"reviewer", "Reviewer"}, {"implementer", "Implementer"}, {"observer", "Observer"}};
}

bool parse_roles(const std::string& body, std::vector<PermissionRole>& out) {
  out.clear();
  JsonValue root;
  const auto* rows = root_array(body, root);
  if (!rows) return false;
  for (const auto& r : *rows) {
    if (!r.is_object()) continue;
    PermissionRole role;
    role.id = str_at(r, "id");
    role.display_name = str_at(r, "display_name");
    role.is_builtin = bool_at(r, "is_builtin");
    role.daily_ungated_quota = opt_int_at(r, "daily_ungated_quota");
    role.max_broadcast_recipients = opt_int_at(r, "max_broadcast_recipients");
    role.can_archive_messages = bool_at(r, "can_archive_messages");
    role.can_update_agent_roles = bool_at(r, "can_update_agent_roles");
    role.can_allocate_tasks = bool_at(r, "can_allocate_tasks");
    role.responsibilities = strings_at(r, "responsibilities");
    out.push_back(std::move(role));
  }
  return true;
}

std::string agent_roles_path(const std::string& agent_id) {
  return "/ca/roles/agent" + query({{"agent_id", agent_id}});
}

std::string role_permissions_text(const PermissionRole& role) {
  std::vector<std::string> parts;
  if (role.can_archive_messages) parts.push_back("archive messages");
  if (role.can_update_agent_roles) parts.push_back("update roles");
  if (role.can_allocate_tasks) parts.push_back("allocate tasks");
  if (parts.empty()) return "none";
  std::string out;
  for (const auto& p : parts) out += (out.empty() ? "" : ", ") + p;
  return out;
}

std::string role_limits_text(const PermissionRole& role) {
  const std::string quota =
      role.daily_ungated_quota ? std::to_string(*role.daily_ungated_quota) + "/day ungated" : "no daily cap";
  const std::string broadcast = role.max_broadcast_recipients
                                    ? std::to_string(*role.max_broadcast_recipients) + " broadcast recipients"
                                    : "any broadcast size";
  return quota + ", " + broadcast;
}

Request assign_role(const std::string& agent_id, const std::string& role_id) {
  return {"POST", "/ca/roles/assign", dump({{"agent_id", JsonValue(agent_id)}, {"role_id", JsonValue(role_id)}})};
}

Request unassign_role(const std::string& agent_id, const std::string& role_id) {
  return {"POST", "/ca/roles/unassign", dump({{"agent_id", JsonValue(agent_id)}, {"role_id", JsonValue(role_id)}})};
}

// ---- MCP tabs ----------------------------------------------------------------------------------

}  // namespace rp::dashboard::ca_settings
