#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace rp::dashboard {

struct AuthResolution {
  bool accounts_initialized = false;
  // Empty when accounts.json does not exist (implicit local overseer per accounts.py), and
  // until someone signs in once it does. Otherwise "Bearer <token>".
  std::string authorization_header;
  // "local" before accounts exist. After a sign-in, the name and role the server gave for the
  // token. Before that, "env-token" under CA_DASHBOARD_TOKEN, which is not an identity.
  std::string account_name;
  std::string error;  // Non-empty if accounts.json exists with the wrong mode.
  std::string role{};  // Empty until the server has said who this is.
};

// Resolves $ROGUE_PLAY_DATA (default ~/RoguePlay-Data).
std::filesystem::path resolve_data_root(
    std::optional<std::string> env_override = std::nullopt);

// Resolves control server auth matching CA's `control/src/server/accounts.py`:
// - If `<data_root>/control/accounts.json` does NOT exist: sends NO Authorization
//   header (sending one before bootstrap causes HTTP 401 on the control server).
// - If `accounts.json` exists: sends `token_env_override` (or CA_DASHBOARD_TOKEN) if
//   non-empty, else nothing. The file is never read; app/account_session signs in.
AuthResolution resolve_auth(
    const std::filesystem::path& data_root,
    std::optional<std::string> token_env_override = std::nullopt);

}  // namespace rp::dashboard
