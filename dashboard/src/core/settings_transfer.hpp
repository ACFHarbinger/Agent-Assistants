#pragma once

// Export and import of dashboard preferences as a JSON file, also the format of the saved
// appearance profiles:
//
//   {"schema": 1, "kind": "ca-dashboard-settings", "exported_at": "<ISO-8601>",
//    "values": {"ui.theme": "velvet", ...}}
//
// Only catalog rows under ui.* and screen_defaults.* travel. auth.*, server.*, window.*,
// logging.*, sessions, workspaces and ui.last_screen never do. An import is all or none: one
// value the catalog rejects stages nothing. Qt-free.

#include <cstddef>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "core/preference_catalog.hpp"

namespace rp::dashboard {

inline constexpr const char* kSettingsFileKind = "ca-dashboard-settings";
inline constexpr int kSettingsFileSchema = 1;
inline constexpr std::size_t kSettingsFileMaxBytes = 1024 * 1024;

// True for a key that may be exported or imported (it must also be a catalog row).
bool transferable_key(std::string_view key);

// The file text for `values` (key -> canonical text), keys outside transferable_key dropped.
std::string settings_file_json(const std::map<std::string, std::string>& values,
                               const std::string& exported_at);

struct SettingsFileRead {
  bool ok = false;
  std::string error;                          // why the whole file was refused
  std::map<std::string, std::string> values;  // accepted, canonical text
  std::vector<std::string> rejected;          // transferable keys whose values failed
  int ignored = 0;                            // keys outside the prefixes or the catalog
};

// Parses and checks a file. ok is false (and values empty) when the file is too big, is not
// the right kind or schema, or any transferable value is rejected.
SettingsFileRead read_settings_file(std::string_view text,
                                    const std::vector<PreferenceDefinition>& catalog);

}  // namespace rp::dashboard
