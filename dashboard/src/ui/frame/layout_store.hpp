#pragma once

// Shared QSettings layout persistence helper (#258).
// Centralizes window geometry/state, last route, splitter sizes, and per-screen
// filter/sort persistence using the canonical Qt-free keys in layout_keys.hpp.

#include <QList>
#include <QSettings>
#include <QString>
#include <QStringList>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "core/layout_keys.hpp"
#include "core/screen.h"

class QMainWindow;
class QSplitter;

namespace rp::dashboard::common {

class LayoutStore {
 public:
  // Optional INI backing file scoped to $ROGUE_PLAY_DATA/dashboard/layout.ini
  // so sandboxes and tests never touch the user's real QSettings file.
  // Passing an empty string reverts to standard user-scoped QSettings.
  static void set_backing_file(const QString& ini_path);
  static QString backing_file();
  static QString backing_file_for_data_root(const std::string& data_root);
  static std::unique_ptr<QSettings> make_settings();

  // Removes the entire persisted "layout" group (geometry, state, last route,
  // splitters, and all screen filter/sort choices).
  static void clear_all();
  // Removes saved filter/sort/pref/splitter entries for one screen (excluding "window").
  static void clear_screen(std::string_view screen_id);
  // Removes saved entries for every screen where `keep(screen_id)` returns false
  // (excluding "window" chrome splitters).
  static void clear_screens_except(const std::function<bool(std::string_view screen_id)>& keep);

  // Scoped session-restore gate: when installed, per-screen splitter/filter/sort
  // loads consult the latest predicate and return defaults/fallbacks when false.
  using ScreenRestorePredicate = std::function<bool(std::string_view screen_id)>;
  static int set_screen_restore_predicate(ScreenRestorePredicate predicate);
  static void clear_screen_restore_predicate(int token);
  static bool may_restore_screen(std::string_view screen_id);

  // Main window geometry & state (QMainWindow::saveGeometry / saveState).
  static void save_window(const QMainWindow* window);
  static bool restore_window(QMainWindow* window);

  // Last open screen + safe route arguments.
  static void save_last_route(const rp::dashboard::NavigationRequest& req);
  static std::optional<rp::dashboard::NavigationRequest> load_last_route();

  // Sidebar nav filter.
  static void save_nav_filter(const QString& query);
  static QString load_nav_filter();

  // Splitter sizes via QSplitter::saveState / restoreState.
  static void save_splitter(std::string_view screen_id,
                            std::string_view name,
                            const QSplitter* splitter);
  static bool restore_splitter(std::string_view screen_id,
                               std::string_view name,
                               QSplitter* splitter);
  // Restores saved state if present (else applies default_sizes) and connects
  // QSplitter::splitterMoved to persist future drags automatically.
  static void bind_splitter(std::string_view screen_id,
                            std::string_view name,
                            QSplitter* splitter,
                            const QList<int>& default_sizes = {});

  // Preference defaults a screen falls back to when it has no saved value of its own. The
  // shell installs a provider over its SettingsStore: given "screen_defaults.<screen>.<name>"
  // (or another catalog key such as "ui.thumbnail_px") it returns the value the person set, or
  // nothing. The load_filter_* calls below consult it before their hard-coded fallback.
  using DefaultProvider = std::function<std::optional<QString>(const std::string& key)>;
  // Returns a token for clear_default_provider, so a window only removes its own provider.
  static int set_default_provider(DefaultProvider provider);
  static void clear_default_provider(int token);
  static std::optional<QString> preference_default(const std::string& key);
  // The raw saved filter value, if this screen has saved one.
  static std::optional<QString> saved_filter_text(std::string_view screen_id, std::string_view name);

  // Per-screen filter values.
  static void save_filter_string(std::string_view screen_id,
                                 std::string_view name,
                                 const QString& value);
  static QString load_filter_string(std::string_view screen_id,
                                    std::string_view name,
                                    const QString& fallback = {});

  static void save_filter_bool(std::string_view screen_id, std::string_view name, bool value);
  static bool load_filter_bool(std::string_view screen_id,
                               std::string_view name,
                               bool fallback = false);

  static void save_filter_int(std::string_view screen_id, std::string_view name, int value);
  static int load_filter_int(std::string_view screen_id, std::string_view name, int fallback = 0);

  static void save_filter_list(std::string_view screen_id,
                               std::string_view name,
                               const QStringList& values);
  static QStringList load_filter_list(std::string_view screen_id,
                                      std::string_view name,
                                      const QStringList& fallback = {});

  // Per-screen sort choices.
  static void save_sort_string(std::string_view screen_id,
                               std::string_view name,
                               const QString& value);
  static QString load_sort_string(std::string_view screen_id,
                                  std::string_view name,
                                  const QString& fallback = {});

  static void save_sort_int(std::string_view screen_id, std::string_view name, int value);
  static int load_sort_int(std::string_view screen_id, std::string_view name, int fallback = 0);
};

}  // namespace rp::dashboard::common
