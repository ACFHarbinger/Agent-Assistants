#pragma once

// CA-only: the typed catalog of the dashboard's own preferences, modelled on Image-Toolkit's
// PreferenceStore. Each key has a scope (which file holds it), a type, a default and an
// optional validator. SettingsStore reads and writes through it. Qt-free.
//
// A screen that needs to remember something adds one row to builtin_preferences() (or calls
// SettingsStore::define() at run time). A key with no row is still stored, as DEVICE scope,
// whatever the account files hold under that name.

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rp::dashboard {

enum class PreferenceScope {
  kDevice,   // this machine: preferences/device.json
  kAccount,  // the person: preferences/accounts/<key>.json
  kSession,  // this run only: memory
};

enum class PreferenceType { kString, kBool, kInt, kDouble };

const char* scope_name(PreferenceScope scope);  // "device", "account", "session"
const char* type_name(PreferenceType type);     // "text", "on/off", "whole number", "number"

struct PreferenceDefinition {
  std::string key;
  PreferenceScope scope = PreferenceScope::kDevice;
  PreferenceType type = PreferenceType::kString;
  std::string default_value;  // canonical text
  // Checks a value already coerced to canonical text; empty accepts any value of the type.
  std::function<bool(const std::string&)> validator;
  std::string label;
};

// The canonical text of `raw` as `type` ("YES" -> "true", " 042 " -> "42"), or nullopt when it
// is not one.
std::optional<std::string> coerce_preference(PreferenceType type, std::string_view raw);

// coerce_preference, then the definition's validator.
std::optional<std::string> accept_preference(const PreferenceDefinition& definition,
                                             std::string_view raw);

// [A-Za-z0-9_-]{1,64}: the control server's account names, and safe as a file name.
bool valid_account_key(std::string_view key);

// Every key the dashboard itself persists (application_preferences() included).
const std::vector<PreferenceDefinition>& builtin_preferences();

// The rows Application Settings edits beyond the original ones: appearance (accent, density,
// corner radius, font, colour overrides, background image), startup, display, the sidebar's
// desk, screen defaults, shortcuts and logging.
const std::vector<PreferenceDefinition>& application_preferences();

}  // namespace rp::dashboard
