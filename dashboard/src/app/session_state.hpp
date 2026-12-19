#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/json/json_util.hpp"
#include "core/screen.h"

class QWidget;

namespace rp::dashboard {

class SettingsStore;

enum class SessionRestoreScope {
  kOff,
  kCurrentTab,
  kCurrentCategory,
  kWholeApp,
};

struct ScreenSessionEntry {
  std::string category;
  std::string custom_state;
  json_util::JsonObject widgets;
};

struct AppSessionSnapshot {
  static constexpr int kSchemaVersion = 1;

  std::string active_screen_id;
  std::string active_category;
  NavigationRequest active_route;
  std::vector<NavigationRequest> nav_history;
  int nav_history_index = -1;
  std::string nav_filter;
  std::vector<std::string> collapsed_nav_groups;
  bool inspector_drawer_expanded = false;
  int inspector_drawer_tab = 0;
  std::map<std::string, ScreenSessionEntry> screens;
};

SessionRestoreScope parse_session_restore_scope(std::string_view raw);
std::string session_restore_scope_id(SessionRestoreScope scope);

// Effective shutdown/startup restore scope from SettingsStore:
// returns kOff when ui.session_restore.enabled is false; otherwise parses
// ui.session_restore.scope (defaulting to kWholeApp).
SessionRestoreScope effective_session_restore_scope(const SettingsStore* settings);

// Whether `screen_id` (in `screen_category`) belongs to `scope` anchored at
// `(anchor_screen_id, anchor_category)`.
bool screen_in_restore_scope(SessionRestoreScope scope,
                             std::string_view screen_id,
                             std::string_view screen_category,
                             std::string_view anchor_screen_id,
                             std::string_view anchor_category);

// Per-account session snapshot path under the dashboard data directory.
std::filesystem::path session_state_file_path(const std::string& data_root,
                                              const std::string& account_layout_ini,
                                              const SettingsStore* settings);

bool save_session_snapshot_file(const std::filesystem::path& path,
                                const AppSessionSnapshot& snapshot);
std::optional<AppSessionSnapshot> load_session_snapshot_file(const std::filesystem::path& path);
void remove_session_snapshot_file(const std::filesystem::path& path);

json_util::JsonValue session_snapshot_to_json(const AppSessionSnapshot& snapshot);
std::optional<AppSessionSnapshot> session_snapshot_from_json(const json_util::JsonValue& value);

// Deterministic recursive capture & restore of interactive Qt controls under `root`.
// Skips qt_* internal helpers, password/secret QLineEdits, read-only fields,
// and widgets marked with property "sessionRestoreSkip" = true.
json_util::JsonObject capture_widget_tree_state(const QWidget* root);
void restore_widget_tree_state(QWidget* root, const json_util::JsonObject& state);

}  // namespace rp::dashboard
