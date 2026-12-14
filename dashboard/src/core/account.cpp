#include "core/account.hpp"

#include <algorithm>

#include "core/ca_control.hpp"
#include "core/json/json_util.hpp"
#include "core/server_config.hpp"

namespace rp::dashboard::account {

HealthIdentity parse_health_identity(int status, const std::string& body) {
  using Kind = HealthIdentity::Kind;
  HealthIdentity out;
  if (status == 0) return out;
  out.kind = Kind::kNotControl;

  json_util::JsonValue root;
  if (!json_util::json_parse(body, root) || !root.is_object()) return out;
  if (status == 401) {
    // Control on a network bind answers /health only to a valid token.
    const auto* error = root.find("error");
    if (error && error->as_string() == "authentication required") out.kind = Kind::kSignInNeeded;
    return out;
  }
  if (status != 200 || !ca::is_control_health(body)) return out;

  const auto* session = root.find("session");
  if (!session || !session->is_object()) return out;
  const auto* initialized = session->find("accounts_initialized");
  if (!initialized || !initialized->is_bool()) return out;
  if (!initialized->as_bool()) {
    out.kind = Kind::kNoAccounts;
    return out;
  }
  out.kind = Kind::kSignInNeeded;
  const auto* who = session->find("account");
  if (!who || !who->is_object()) return out;
  const auto* name = who->find("name");
  const auto* role = who->find("role");
  if (!name || !role || !valid_account_name(name->as_string()) || role->as_string().empty()) return out;
  out.kind = Kind::kSignedIn;
  out.name = name->as_string();
  out.role = role->as_string();
  return out;
}

bool valid_account_name(const std::string& name) {
  if (name.empty() || name.size() > 64) return false;
  return std::all_of(name.begin(), name.end(), [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
  });
}

std::string clean_token(const std::string& raw) {
  const auto first = raw.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) return {};
  const std::string token = raw.substr(first, raw.find_last_not_of(" \t\r\n") - first + 1);
  const bool printable = std::all_of(token.begin(), token.end(), [](unsigned char c) { return c > 0x20 && c < 0x7f; });
  return printable ? token : std::string();
}

std::vector<std::string> parse_profiles(const std::string& joined) {
  std::vector<std::string> out;
  std::size_t start = 0;
  while (start <= joined.size()) {
    std::size_t end = joined.find(',', start);
    if (end == std::string::npos) end = joined.size();
    const std::string name = joined.substr(start, end - start);
    if (valid_account_name(name) && std::find(out.begin(), out.end(), name) == out.end()) out.push_back(name);
    start = end + 1;
  }
  return out;
}

std::string add_profile(const std::string& joined, const std::string& name) {
  std::string out;
  for (const auto& known : parse_profiles(joined + "," + name)) {
    if (!out.empty()) out += ',';
    out += known;
  }
  return out;
}

std::string token_key(const std::filesystem::path& data_root, const std::string& host, int port,
                      const std::string& name) {
  std::error_code ec;
  const auto canonical = std::filesystem::weakly_canonical(data_root, ec);
  const std::string root = ec || canonical.empty() ? data_root.string() : canonical.string();
  // Every spelling of this machine is one host; the port still tells servers apart.
  const std::string server = (is_loopback_host(host) ? "loopback" : url_host(host)) + ":" + std::to_string(port);
  return name + "@" + server + "|" + root;
}

std::string identity_key(const AuthResolution& auth) {
  if (auth.accounts_initialized && !auth.role.empty()) return auth.account_name;
  return kLocalIdentity;
}

}  // namespace rp::dashboard::account
