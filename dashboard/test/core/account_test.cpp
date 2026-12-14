// core/account: what /health says about a token, the remembered names and the keyring key.

#include <cstdlib>
#include <iostream>
#include <string>

#include "core/account.hpp"

namespace {

int failures = 0;

void check(bool ok, const char* what) {
  if (!ok) {
    ++failures;
    std::cerr << "FAIL: " << what << "\n";
  }
}

std::string health(const std::string& session) {
  return R"({"ok": true, "service": "ca-control", "session": )" + session + "}";
}

}  // namespace

int main() {
  namespace account = rp::dashboard::account;
  using Kind = account::HealthIdentity::Kind;

  const auto who = account::parse_health_identity(
      200, health(R"({"accounts_initialized": true, "account": {"name": "partner1", "role": "partner"}})"));
  check(who.kind == Kind::kSignedIn && who.name == "partner1" && who.role == "partner", "signed in");
  check(account::parse_health_identity(200, health(R"({"accounts_initialized": true, "account": null})")).kind ==
            Kind::kSignInNeeded,
        "a bad token or disabled account has no account");
  check(account::parse_health_identity(
            200, health(R"({"accounts_initialized": false, "account": {"name": "local", "role": "overseer"}})"))
                .kind == Kind::kNoAccounts,
        "before accounts exist the local account is not a sign-in");
  check(account::parse_health_identity(401, R"({"error": "authentication required"})").kind == Kind::kSignInNeeded,
        "a network bind refuses /health without a token");
  check(account::parse_health_identity(401, R"({"error": "who are you"})").kind == Kind::kNotControl,
        "another server's 401 is not control");
  check(account::parse_health_identity(0, "").kind == Kind::kUnreachable, "no reply");
  check(account::parse_health_identity(200, R"({"service": "other"})").kind == Kind::kNotControl, "not control");
  check(account::parse_health_identity(200, health(R"({"account": null})")).kind == Kind::kNotControl,
        "no accounts_initialized");

  check(account::clean_token("  abc-DEF_123\n") == "abc-DEF_123", "pasted token is trimmed");
  check(account::clean_token("a b").empty() && account::clean_token("a\r\nX-Evil: 1").empty() &&
            account::clean_token("   ").empty() && account::clean_token("t\xc3\xb3k").empty(),
        "not a token");

  check(account::add_profile("", "lead") == "lead", "first profile");
  check(account::add_profile("lead,partner1", "lead") == "lead,partner1", "kept once");
  check(account::add_profile("lead,bad name,,lead", "lead2") == "lead,lead2", "bad entries dropped");

  const std::string a = account::token_key("/data/one", "127.0.0.1", 8878, "lead");
  check(a == account::token_key("/data/one", "localhost", 8878, "lead"), "every spelling of this machine");
  check(a != account::token_key("/data/one", "127.0.0.1", 9999, "lead"), "per server port on this machine too");
  check(a != account::token_key("/data/two", "127.0.0.1", 8878, "lead"), "per data root");
  check(a != account::token_key("/data/one", "127.0.0.1", 8878, "lead2"), "per account");
  check(a != account::token_key("/data/one", "example.test", 8878, "lead"), "per remote server");

  rp::dashboard::AuthResolution auth;
  auth.account_name = "local";
  check(account::identity_key(auth) == "local", "no accounts");
  auth.accounts_initialized = true;
  auth.account_name = "env-token";
  check(account::identity_key(auth) == "local", "an unverified override is not an identity");
  auth.account_name = "Lead_2";
  auth.role = "overseer";
  check(account::identity_key(auth) == "Lead_2", "the server's name, as given");

  if (failures) return EXIT_FAILURE;
  std::cout << "account core: all checks passed\n";
  return EXIT_SUCCESS;
}
