#include "ca_ops_core.hpp"
#include "ca_ops_core_detail.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>

namespace rp::dashboard::ca_overview_ops {

using json_util::JsonArray;
using json_util::JsonObject;
using json_util::JsonValue;

using detail_ca_ops_core::body_array;

namespace {

std::string with_workspace(const char* path, const std::string& workspace) {
  return std::string(path) + "?workspace=" + query_value(workspace);
}

// A schema property's empty value, for arguments_template.
JsonValue empty_for(const JsonValue& schema) {
  if (const JsonValue* def = schema.find("default")) return *def;
  std::string type = str_at(schema, "type");
  if (type.empty()) {
    // "type": ["string", "null"] -> the first non-null entry.
    for (const auto& t : array_at(schema, "type")) {
      if (t.is_string() && t.as_string() != "null") {
        type = t.as_string();
        break;
      }
    }
  }
  if (type == "string") return JsonValue(std::string());
  if (type == "integer" || type == "number") return JsonValue(0);
  if (type == "boolean") return JsonValue(false);
  if (type == "array") return JsonValue(JsonArray{});
  if (type == "object") return JsonValue(JsonObject{});
  return JsonValue(nullptr);
}

}  // namespace

std::vector<std::pair<std::string, std::string>> ops_tabs() {
  return {{"system", "System"}, {"usage", "Usage"}, {"tools", "Tools"},
          {"wakes", "Wakes"}, {"scorecard", "Scorecard"}, {"rp-credit", "Rogue Play credit"}};
}

// ---- System --------------------------------------------------------------------------------

bool parse_system_snapshot(const std::string& body, SystemSnapshot& out) {
  out = {};
  JsonValue root;
  if (!parse_json(body, root) || !root.is_object()) return false;
  out.fetched_at = int_at(root, "fetched_at");
  out.cpu_total_percent = num_at(root, "cpu_total_percent");
  for (const auto& c : array_at(root, "cpus")) {
    if (c.is_object()) out.cpus.push_back({str_at(c, "name"), num_at(c, "usage_percent"), int_at(c, "freq_mhz")});
  }
  if (const JsonValue* mem = root.find("memory"); mem && mem->is_object()) {
    out.mem_total = num_at(*mem, "total_bytes");
    out.mem_used = num_at(*mem, "used_bytes");
    out.mem_available = num_at(*mem, "available_bytes");
  }
  if (const JsonValue* swap = root.find("swap"); swap && swap->is_object()) {
    out.swap_total = num_at(*swap, "total_bytes");
    out.swap_used = num_at(*swap, "used_bytes");
  }
  for (const auto& d : array_at(root, "disks")) {
    if (!d.is_object()) continue;
    out.disks.push_back({str_at(d, "name"), str_at(d, "mount_point"), str_at(d, "file_system"),
                         num_at(d, "total_bytes"), num_at(d, "available_bytes"),
                         num_at(d, "read_bytes_total"), num_at(d, "written_bytes_total")});
  }
  if (const JsonValue* gpu = root.find("gpu"); gpu && gpu->is_object()) {
    out.gpu_available = bool_at(*gpu, "available");
    out.gpu_detail = str_at(*gpu, "detail");
    for (const auto& g : array_at(*gpu, "gpus")) {
      if (!g.is_object()) continue;
      out.gpus.push_back({int_at(g, "index"), str_at(g, "name"), num_at(g, "usage_percent"),
                          num_at(g, "mem_used_bytes"), num_at(g, "mem_total_bytes")});
    }
  }
  for (const auto& p : array_at(root, "processes")) {
    if (!p.is_object()) continue;
    out.processes.push_back({int_at(p, "pid"), str_at(p, "name"), num_at(p, "cpu_percent"),
                             num_at(p, "mem_bytes"), str_at(p, "harness"), str_at(p, "workspace")});
  }
  return true;
}

double ratio_percent(double used, double total) { return total > 0 ? used / total * 100.0 : 0.0; }

std::pair<double, double> disk_rates(const SystemSnapshot& previous, const SystemSnapshot& next,
                                     const std::string& mount_point) {
  const auto find = [&](const SystemSnapshot& snap) -> const DiskRow* {
    for (const auto& d : snap.disks) {
      if (d.mount_point == mount_point) return &d;
    }
    return nullptr;
  };
  const DiskRow* before = find(previous);
  const DiskRow* after = find(next);
  if (!before || !after) return {0.0, 0.0};
  const double dt = static_cast<double>(std::max<int64_t>(1, next.fetched_at - previous.fetched_at));
  return {std::max(0.0, (after->read_bytes_total - before->read_bytes_total) / dt),
          std::max(0.0, (after->written_bytes_total - before->written_bytes_total) / dt)};
}

Tone load_tone(double percent) {
  if (percent >= 90) return Tone::kError;
  if (percent >= 75) return Tone::kWarn;
  return Tone::kNormal;
}

// ---- Usage ---------------------------------------------------------------------------------

namespace {

QuotaRow quota_from(const JsonValue& q) {
  QuotaRow row;
  row.agent_id = str_at(q, "agent_id");
  row.provider = str_at(q, "provider");
  row.harness_title = str_at(q, "harness_title", row.agent_id);
  row.status = str_at(q, "status");
  row.detail = str_at(q, "detail");
  row.fetched_at = int_at(q, "fetched_at");
  row.balance = str_at(q, "balance");
  if (const JsonValue* info = q.find("balance_info"); info && info->is_object()) {
    row.balance_info = format_number(num_at(*info, "total"), 2) + " " + str_at(*info, "currency");
  }
  for (const auto& w : array_at(q, "windows")) {
    if (!w.is_object()) continue;
    QuotaWindow window;
    window.label = str_at(w, "label");
    window.used_percent = int_at(w, "used_percent");
    window.remaining_percent = int_at(w, "remaining_percent");
    if (const auto at = opt_num_at(w, "resets_at")) window.resets_at = static_cast<int64_t>(*at);
    row.windows.push_back(std::move(window));
  }
  return row;
}

}  // namespace

bool parse_quotas(const std::string& body, std::vector<QuotaRow>& out) {
  out.clear();
  JsonValue root;
  const auto* rows = body_array(body, root);
  if (!rows) return false;
  for (const auto& q : *rows) {
    if (q.is_object()) out.push_back(quota_from(q));
  }
  return true;
}

bool parse_quota(const std::string& body, QuotaRow& out) {
  out = {};
  JsonValue root;
  if (!parse_json(body, root) || !root.is_object()) return false;
  out = quota_from(root);
  return true;
}

std::string quota_windows_text(const QuotaRow& quota) {
  std::string text;
  for (const auto& w : quota.windows) {
    if (!text.empty()) text += ", ";
    text += (w.label.empty() ? std::string("window") : w.label) + " " + std::to_string(w.used_percent) +
            "% used";
  }
  return text.empty() ? "-" : text;
}

int64_t quota_peak_used(const QuotaRow& quota) {
  int64_t peak = -1;
  for (const auto& w : quota.windows) peak = std::max(peak, w.used_percent);
  return peak;
}

Tone quota_tone(const QuotaRow& quota) {
  if (quota.status != "ok") return Tone::kMuted;
  const int64_t peak = quota_peak_used(quota);
  if (peak >= 90) return Tone::kError;
  if (peak >= 75) return Tone::kWarn;
  return Tone::kOk;
}

std::string quota_refresh_body(const std::string& agent_id) {
  return json_util::json_stringify(JsonValue(JsonObject{{"agent_id", agent_id}}));
}

bool parse_health(const std::string& body, std::vector<HealthRow>& out) {
  out.clear();
  JsonValue root;
  const auto* rows = body_array(body, root);
  if (!rows) return false;
  for (const auto& h : *rows) {
    if (!h.is_object()) continue;
    HealthRow row;
    row.agent_id = str_at(h, "agentId");
    row.provider = str_at(h, "provider");
    row.harness_title = str_at(h, "harnessTitle", row.agent_id);
    row.installed = bool_at(h, "installed");
    row.authenticated = opt_bool_at(h, "authenticated");
    row.detail = str_at(h, "detail");
    row.checked_at = str_at(h, "checkedAt");
    row.auth_expires_at = str_at(h, "authExpiresAt");
    out.push_back(std::move(row));
  }
  return true;
}

std::string health_state(const HealthRow& row) {
  if (!row.installed) return "not installed";
  if (!row.authenticated) return "sign-in unknown";
  return *row.authenticated ? "ready" : "not signed in";
}

Tone health_tone(const HealthRow& row) {
  if (!row.installed) return Tone::kMuted;
  if (!row.authenticated) return Tone::kWarn;
  return *row.authenticated ? Tone::kOk : Tone::kError;
}

bool parse_budget(const std::string& body, BudgetRow& out, bool& has) {
  out = {};
  has = false;
  JsonValue root;
  if (!parse_json(body, root)) return false;
  if (root.is_null()) return true;
  if (!root.is_object()) return false;
  out.agent_id = str_at(root, "agent_id");
  out.limit_units = num_at(root, "limit_units");
  out.spent_units = num_at(root, "spent_units");
  out.paused = bool_at(root, "paused");
  out.updated_at = str_at(root, "updated_at");
  has = true;
  return true;
}

std::string budget_path(const std::string& agent_id) { return "/ca/budget?agent=" + query_value(agent_id); }

double budget_ratio(const BudgetRow& row) {
  return row.limit_units > 0 ? row.spent_units / row.limit_units * 100.0 : 0.0;
}

Tone budget_tone(const BudgetRow& row) {
  const double ratio = budget_ratio(row);
  if (row.paused || ratio >= 90) return Tone::kError;
  if (ratio >= 75) return Tone::kWarn;
  return Tone::kOk;
}

std::string set_budget_body(const std::string& agent, double limit) {
  return json_util::json_stringify(JsonValue(JsonObject{{"agent", agent}, {"limit", limit}}));
}

std::string record_usage_body(const std::string& agent, double amount) {
  return json_util::json_stringify(JsonValue(JsonObject{{"agent", agent}, {"amount", amount}}));
}

std::string resume_body(const std::string& agent) {
  return json_util::json_stringify(JsonValue(JsonObject{{"agent", agent}}));
}

UsageKpis usage_kpis(const std::vector<BudgetRow>& budgets, const std::vector<QuotaRow>& quotas) {
  UsageKpis k;
  k.total_budgets = static_cast<int64_t>(budgets.size());
  for (const auto& b : budgets) (b.paused ? k.paused_agents : k.active_budgets) += 1;
  k.total_quotas = static_cast<int64_t>(quotas.size());
  for (const auto& q : quotas) {
    if (q.status == "ok") ++k.live_quotas;
  }
  return k;
}

// ---- Tools ---------------------------------------------------------------------------------

std::string creative_tools_path(const std::string& workspace) {
  return with_workspace(kCreativeToolsPath, workspace);
}
std::string external_mcp_path(const std::string& workspace) {
  return with_workspace(kExternalMcpPath, workspace);
}
std::string mcp_servers_path(const std::string& workspace) {
  return with_workspace(kMcpClientServersPath, workspace);
}
std::string mcp_tools_path(const std::string& workspace, const std::string& key) {
  return with_workspace(kMcpClientToolsPath, workspace) + "&key=" + query_value(key);
}

bool mcp_call_body(const std::string& workspace, const std::string& key, const std::string& tool,
                   const std::string& arguments_json, std::string& body, std::string& error) {
  JsonValue args;
  std::string parse_error;
  const std::string text = arguments_json.find_first_not_of(" \t\r\n") == std::string::npos
                               ? std::string("{}")
                               : arguments_json;
  if (!json_util::json_parse(text, args, &parse_error)) {
    error = "arguments are not valid JSON" + (parse_error.empty() ? "" : ": " + parse_error);
    return false;
  }
  if (!args.is_object()) {
    error = "arguments must be a JSON object";
    return false;
  }
  body = json_util::json_stringify(JsonValue(JsonObject{
      {"workspace", workspace}, {"key", key}, {"tool", tool}, {"arguments", args}}));
  return true;
}

bool parse_creative_tools(const std::string& body, CreativeToolsStatus& out) {
  out = {};
  JsonValue root;
  if (!parse_json(body, root) || !root.is_object()) return false;
  out.workspace = str_at(root, "workspace");
  out.written_configs = strings_at(root, "writtenConfigs");
  for (const auto& t : array_at(root, "tools")) {
    if (!t.is_object()) continue;
    CreativeTool tool;
    tool.key = str_at(t, "key");
    tool.display_name = str_at(t, "displayName", tool.key);
    tool.transport = str_at(t, "transport");
    if (const auto port = opt_num_at(t, "port")) tool.port = static_cast<int64_t>(*port);
    tool.gated_flag = str_at(t, "gatedFlag");
    tool.binary_found = bool_at(t, "binaryFound");
    tool.binary_path = str_at(t, "binaryPath");
    tool.app_running = bool_at(t, "appRunning");
    tool.off_device_data = bool_at(t, "offDeviceData");
    if (tool.off_device_data) tool.display_name += " (off-device data)";
    tool.enabled = bool_at(t, "enabled");
    out.tools.push_back(std::move(tool));
  }
  return true;
}

bool parse_external_mcp(const std::string& body, ExternalMcpStatus& out) {
  out = {};
  JsonValue root;
  if (!parse_json(body, root) || !root.is_object()) return false;
  out.workspace = str_at(root, "workspace");
  out.written_configs = strings_at(root, "writtenConfigs");
  for (const auto& s : array_at(root, "servers")) {
    if (!s.is_object()) continue;
    ExternalServer server;
    server.key = str_at(s, "key");
    server.display_name = str_at(s, "displayName", server.key);
    server.docs_url = str_at(s, "docsUrl");
    if (const JsonValue* auth = s.find("auth"); auth && auth->is_object()) {
      server.auth_kind = str_at(*auth, "kind");
      server.auth_env_var = str_at(*auth, "env_var");
      server.auth_setup_cmd = str_at(*auth, "setup_cmd");
    }
    server.auth_configured = opt_bool_at(s, "authConfigured");
    server.notes = str_at(s, "notes");
    server.launcher_found = bool_at(s, "launcherFound");
    server.launcher_path = str_at(s, "launcherPath");
    server.remote_url = str_at(s, "url");
    server.enabled = bool_at(s, "enabled");
    out.servers.push_back(std::move(server));
  }
  return true;
}

bool parse_mcp_servers(const std::string& body, std::vector<McpServer>& out) {
  out.clear();
  JsonValue root;
  const auto* rows = body_array(body, root);
  if (!rows) return false;
  for (const auto& s : *rows) {
    if (!s.is_object()) continue;
    out.push_back({str_at(s, "key"), str_at(s, "displayName", str_at(s, "key")), str_at(s, "kind"),
                   str_at(s, "command"), strings_at(s, "args")});
  }
  return true;
}

bool parse_mcp_tools(const std::string& body, std::vector<McpTool>& out) {
  out.clear();
  JsonValue root;
  const auto* rows = body_array(body, root);
  if (!rows) return false;
  for (const auto& t : *rows) {
    if (!t.is_object()) continue;
    McpTool tool;
    tool.name = str_at(t, "name");
    tool.description = str_at(t, "description");
    const JsonValue* schema = t.find("inputSchema");
    tool.input_schema_json = schema && !schema->is_null() ? json_util::json_stringify(*schema) : "{}";
    out.push_back(std::move(tool));
  }
  return true;
}

bool parse_mcp_call(const std::string& body, McpCallResult& out) {
  out = {};
  JsonValue root;
  if (!parse_json(body, root) || !root.is_object()) return false;
  out.is_error = bool_at(root, "is_error");
  out.text = str_at(root, "text");
  return true;
}

std::string arguments_template(const std::string& input_schema_json) {
  JsonValue schema;
  JsonObject args;
  if (json_util::json_parse(input_schema_json, schema) && schema.is_object()) {
    if (const JsonValue* props = schema.find("properties"); props && props->is_object()) {
      for (const auto& [name, prop] : *props->as_object()) args[name] = empty_for(prop);
    }
  }
  return json_util::json_stringify(JsonValue(args), true);
}

std::string external_auth_text(const ExternalServer& server) {
  if (server.auth_kind.empty() || server.auth_kind == "none") return "none";
  const std::string kind = server.auth_kind == "api_key"         ? "API key"
                           : server.auth_kind == "session_login" ? "session login"
                           : server.auth_kind == "oauth"         ? "OAuth sign-in"
                                                                 : server.auth_kind;
  if (!server.auth_configured) return kind;
  return kind + (*server.auth_configured ? " (set)" : " (not found)");
}

std::string external_auth_hint(const ExternalServer& server) {
  if (server.auth_kind == "api_key" && !server.auth_env_var.empty()) {
    return "export " + server.auth_env_var + " in the shell you start the agent CLI from";
  }
  if (server.auth_kind == "session_login" && !server.auth_setup_cmd.empty()) {
    return "run " + server.auth_setup_cmd + " in a terminal";
  }
  if (server.auth_kind == "oauth" && !server.auth_setup_cmd.empty()) {
    return "sign in once per agent CLI: run " + server.auth_setup_cmd + " in a terminal (or /mcp in the CLI)";
  }
  return {};
}

}  // namespace rp::dashboard::ca_overview_ops
