#include "core/auth.hpp"

#include "core/ca_control.hpp"

#include <cstdlib>
#include <sys/stat.h>

namespace rp::dashboard {

namespace {

std::filesystem::path expand_home(const std::string& raw) {
  if (!raw.empty() && raw[0] == '~' && (raw.size() == 1 || raw[1] == '/')) {
    const char* home = std::getenv("HOME");
    if (home != nullptr && home[0] != '\0') {
      if (raw.size() == 1) return std::filesystem::path(home);
      return std::filesystem::path(home) / raw.substr(2);
    }
  }
  return std::filesystem::path(raw);
}

}  // namespace

std::filesystem::path resolve_data_root(std::optional<std::string> env_override) {
  if (env_override.has_value() && !env_override->empty()) {
    return expand_home(*env_override);
  }
  const char* env = std::getenv("ROGUE_PLAY_DATA");
  if (env != nullptr && env[0] != '\0') {
    return expand_home(env);
  }
  return expand_home("~/RoguePlay-Data");
}

AuthResolution resolve_auth(const std::filesystem::path& data_root,
                            std::optional<std::string> token_env_override) {
  AuthResolution out;
  const std::filesystem::path acct_path = data_root / ca::kAccountsDir / ca::kAccountsFile;
  std::error_code ec;
  if (!std::filesystem::exists(acct_path, ec)) {
    out.accounts_initialized = false;
    out.account_name = "local";
    return out;
  }

  out.accounts_initialized = true;

  std::string env_token;
  if (token_env_override.has_value()) {
    env_token = *token_env_override;
  } else if (const char* env = std::getenv(ca::kDashboardTokenEnv); env != nullptr) {
    env_token = env;
  }
  if (!env_token.empty()) {
    out.authorization_header = "Bearer " + env_token;
    out.account_name = "env-token";
    return out;
  }

  // The file is only stat'ed, never opened: it holds every account's token. Without the
  // override the dashboard signs in (app/account_session).
  struct stat st {};
  if (::stat(acct_path.c_str(), &st) != 0) {
    out.error = "Could not stat accounts.json";
  } else if ((st.st_mode & 0777) != 0600) {
    out.error = "accounts.json must have mode 0600";
  }
  return out;
}

}  // namespace rp::dashboard
