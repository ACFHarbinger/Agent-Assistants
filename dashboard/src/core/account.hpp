#pragma once

// Who the dashboard is signed in as: what GET /health says about a token, the names the
// chooser remembers, and the keyring key a saved token lives under. Qt-free.

#include <filesystem>
#include <string>
#include <vector>

#include "core/auth.hpp"

namespace rp::dashboard::account {

// Device-wide SettingsStore keys. Names only, never tokens.
inline constexpr const char* kProfilesSetting = "auth.profiles";  // comma-separated names
inline constexpr const char* kLastAccountSetting = "auth.last_account";
// The identity of per-account settings before any account exists.
inline constexpr const char* kLocalIdentity = "local";

struct HealthIdentity {
  enum class Kind {
    kUnreachable,   // no reply
    kNotControl,    // something else answers there: send it no token
    kNoAccounts,    // control, with no accounts store
    kSignInNeeded,  // control, with accounts, and no account for what was sent
    kSignedIn,      // control says whose token it is
  };
  Kind kind = Kind::kUnreachable;
  std::string name;  // kSignedIn only
  std::string role;  // kSignedIn only
};

// Reads the reply to GET /health (`status` 0: no reply).
HealthIdentity parse_health_identity(int status, const std::string& body);

// control/src/server/accounts.py: [a-zA-Z0-9_-]{1,64}.
bool valid_account_name(const std::string& name);

// A pasted token without surrounding space, or "" when it cannot go in a header.
std::string clean_token(const std::string& raw);

std::vector<std::string> parse_profiles(const std::string& joined);
// `joined` with `name` added once; invalid names are dropped.
std::string add_profile(const std::string& joined, const std::string& name);

// The keyring key of `name`'s token. The data root keeps installs and test homes apart. Each
// server (host and port) gets its own entry, so a saved token is sent only where it was
// signed in.
std::string token_key(const std::filesystem::path& data_root, const std::string& host, int port,
                      const std::string& name);

// The key for per-account settings: the name the server gave, else "local".
std::string identity_key(const AuthResolution& auth);

}  // namespace rp::dashboard::account
