// Application Settings parity, Qt-free part: every catalog row survives a write, save and
// reload; ThemeOptions round-trips through the appearance rows; import and export keep to the
// allowlist and are all or none; shortcut text checks. Fixtures live under /var/tmp.

#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include <unistd.h>

#include "core/global_shortcuts.hpp"
#include "core/preference_catalog.hpp"
#include "core/settings_store.hpp"
#include "core/settings_transfer.hpp"
#include "core/theme.hpp"
#include "core/theme_settings.hpp"

using namespace rp::dashboard;
namespace fs = std::filesystem;

namespace {

int g_failures = 0;

void check(bool cond, const std::string& label) {
  if (!cond) {
    std::cerr << "FAIL: " << label << "\n";
    ++g_failures;
  }
}

fs::path fresh_root(const std::string& name) {
  const fs::path root = fs::path("/var/tmp") / ("settings-parity-test-" + std::to_string(::getpid())) / name;
  std::error_code ec;
  fs::remove_all(root, ec);
  fs::create_directories(root, ec);
  return root;
}

// A valid value other than the default, from a fixed list of candidates.
std::string sample_value(const PreferenceDefinition& row) {
  std::vector<std::string> candidates;
  switch (row.type) {
    case PreferenceType::kBool:
      return row.default_value == "true" ? "false" : "true";
    case PreferenceType::kDouble:
      candidates = {"1.2", "0.9"};
      break;
    case PreferenceType::kInt:
      candidates = {"12", "4", "1", "2", "3", "70", "64", "250", "50", "8", "16", "0"};
      break;
    case PreferenceType::kString:
      candidates = {"#2a2440",        "obsidian",        "compact",   "tile",    "DejaVu Sans",
                    "/var/tmp/settings-parity-bg.png",   "jobs",      "pending", "video",
                    "Ctrl+Alt+S",     "warning",         "lead,partner1", "lead", "sample-text",
                    "current_tab",    "review"};
      break;
  }
  for (const auto& candidate : candidates) {
    if (candidate == row.default_value) continue;
    if (accept_preference(row, candidate)) return *accept_preference(row, candidate);
  }
  return {};
}

void test_every_row_round_trips() {
  const fs::path root = fresh_root("round-trip");
  SettingsStore store(SettingsStore::default_path(root));
  store.load();
  std::map<std::string, std::string> written;
  for (const auto& row : builtin_preferences()) {
    if (row.scope == PreferenceScope::kSession) continue;
    const std::string value = sample_value(row);
    check(!value.empty(), row.key + " has a non-default sample value");
    if (value.empty()) continue;
    check(store.set_value(row.key, value), row.key + " accepts " + value);
    written[row.key] = value;
  }
  check(store.save(), "save every row");
  SettingsStore reread(SettingsStore::default_path(root));
  check(reread.load(), "reload");
  int same = 0;
  for (const auto& [key, value] : written) {
    if (reread.value(key) == value && reread.contains(key)) {
      ++same;
    } else {
      check(false, key + " reads back as written (" + reread.value(key) + " != " + value + ")");
    }
  }
  check(same == static_cast<int>(written.size()) && same > 100,
        "every row read back (" + std::to_string(same) + ")");
  // Reset to default is the per-row reset: the key is gone from disk after a save.
  reread.reset_to_default("ui.colors.velvet.button_bg");
  reread.save();
  SettingsStore third(SettingsStore::default_path(root));
  third.load();
  check(!third.contains("ui.colors.velvet.button_bg") && third.value("ui.colors.velvet.button_bg").empty(),
        "per-colour reset leaves the key unset on disk");
}

void test_catalog_rows() {
  SettingsStore store("unused/preferences/device.json");
  int colours = 0;
  for (const auto& row : builtin_preferences()) {
    if (row.key.rfind("ui.colors.", 0) == 0) {
      ++colours;
      check(row.default_value.empty() && row.scope == PreferenceScope::kAccount,
            row.key + " defaults to the palette");
      check(!accept_preference(row, "#zzzzzz") && !accept_preference(row, "red"),
            row.key + " rejects non-hex");
    }
  }
  check(colours == 60, "60 colour rows (20 tokens x 3 themes)");
  auto accepts = [&](const char* key, const char* value) {
    const auto* row = store.definition(key);
    return row && accept_preference(*row, value).has_value();
  };
  check(store.value("ui.theme") == kDefaultThemeId, "catalog default theme matches kDefaultThemeId");
  check(accepts("ui.font_family", "DejaVu Sans") && !accepts("ui.font_family", "a;b{") &&
            !accepts("ui.font_family", "x;}QWidget{"),
        "font family validator");
  check(accepts("ui.background.path", "/var/tmp/bg.png") && !accepts("ui.background.path", "bg.png") &&
            !accepts("ui.background.path", "https://x") &&
            !accepts("ui.background.path", ("/" + std::string(4096, 'a')).c_str()),
        "background path validator");
  check(accepts("ui.background.fit", "tile") && !accepts("ui.background.fit", "cover"), "fit enum");
  check(accepts("ui.background.opacity", "10") && !accepts("ui.background.opacity", "9") &&
            accepts("ui.background.dim", "90") && !accepts("ui.background.dim", "91") &&
            !accepts("ui.background.surface_opacity", "59"),
        "background ranges");
  check(accepts("ui.corner_radius", "12") && !accepts("ui.corner_radius", "5"), "radius choices");
  check(accepts("ui.startup_screen", "jobs") && accepts("ui.startup_screen", "") &&
            !accepts("ui.startup_screen", "no-such-screen"),
        "start screen must be a known screen");
  check(store.value("ui.session_restore.enabled") == "true" &&
            accepts("ui.session_restore.enabled", "false") &&
            store.value("ui.session_restore.scope") == "whole_app" &&
            accepts("ui.session_restore.scope", "current_tab") &&
            accepts("ui.session_restore.scope", "current_category") &&
            accepts("ui.session_restore.scope", "whole_app") &&
            !accepts("ui.session_restore.scope", "invalid_scope"),
        "session restore preferences validate");
  check(accepts("ui.thumbnail_px", "64") && !accepts("ui.thumbnail_px", "63") &&
            !accepts("ui.thumbnail_px", "513"),
        "thumbnail range");
  check(store.value("ui.extract_wheel_seek_ms") == "100" &&
            accepts("ui.extract_wheel_seek_ms", "10") &&
            accepts("ui.extract_wheel_seek_ms", "60000") &&
            !accepts("ui.extract_wheel_seek_ms", "9") &&
            !accepts("ui.extract_wheel_seek_ms", "60001"),
        "extract wheel seek range");
  check(accepts("screen_defaults.tasks.status", "done") &&
            !accepts("screen_defaults.tasks.status", "anything"),
        "screen default enum");
  for (const auto& row : builtin_preferences()) {
    if (row.key.rfind("screen_defaults.", 0) != 0) continue;
    for (const char* banned : {"tier", "tag", "age", "lock", "exclude", "safe", "search"}) {
      check(row.key.find(banned) == std::string::npos, row.key + " is not a filter default we exclude");
    }
  }
  check(store.scope_of("logging.to_file") == PreferenceScope::kDevice, "logging stays on the device");
}

void test_theme_options_round_trip() {
  const fs::path root = fresh_root("theme-options");
  SettingsStore store(SettingsStore::default_path(root));
  store.load();
  ThemeOptions o;
  o.theme_id = "parchment";
  o.font_scale = 1.15;
  o.accent_override = "#10b981";
  o.density = UiDensity::Compact;
  o.corner_radius = 12;
  o.font_family = "DejaVu Sans";
  o.colors["parchment"]["button_bg"] = "#ddeeff";
  o.colors["obsidian"]["text"] = "#fefefe";
  o.background.enabled = true;
  o.background.global.path = "/var/tmp/bg.png";
  o.background.global.fit = BackgroundFit::Tile;
  o.background.global.opacity = 40;
  o.background.global.dim = 10;
  o.background.surface_opacity = 80;
  o.background.per_theme = true;
  o.background.by_theme["velvet"].path = "/var/tmp/velvet.png";
  check(store_theme_options(store, o), "storing options changes the store");
  check(store.save(), "save options");
  SettingsStore reread(SettingsStore::default_path(root));
  reread.load();
  check(load_theme_options(reread) == normalize_theme_options(o), "options round-trip through the rows");
  check(!store_theme_options(reread, o), "storing the same options again changes nothing");

  SettingsStore empty(SettingsStore::default_path(fresh_root("theme-defaults")));
  empty.load();
  check(!store_theme_options(empty, ThemeOptions{}) && empty.size() == 0,
        "default options write nothing (a reset key stays unset)");
  check(load_theme_options(empty) == normalize_theme_options(ThemeOptions{}),
        "an empty store reads as the default options");
  check(appearance_keys().size() == 6 + 60 + 7 + 12, "85 appearance keys");
  check(is_appearance_key("ui.colors.velvet.focus_ring") && !is_appearance_key("ui.last_screen"),
        "appearance key test");
}

void test_transfer() {
  const fs::path root = fresh_root("transfer");
  SettingsStore source(SettingsStore::default_path(root / "a"));
  source.load();
  source.set_value("ui.theme", "obsidian");
  source.set_value("ui.colors.obsidian.button_bg", "#2a2440");
  source.set_value("ui.background.path", "/var/tmp/bg.png");
  source.set_value("screen_defaults.jobs.status", "2");
  source.set_value("ui.shortcuts.global.settings", "Ctrl+Alt+S");
  source.set_value("server.port", "8890");      // never exported
  source.set_value("auth.profiles", "lead");    // never exported
  source.set_value("window.width", "1500");     // never exported
  source.set_value("logging.to_file", "true");  // never exported
  std::map<std::string, std::string> values;
  for (const auto& row : source.definitions()) {
    if (source.contains(row.key)) values[row.key] = source.value(row.key);
  }
  const std::string text = settings_file_json(values, "2026-12-16T00:00:00Z");
  check(text.find("server.port") == std::string::npos && text.find("auth.") == std::string::npos &&
            text.find("window.") == std::string::npos && text.find("logging.") == std::string::npos,
        "export leaves out server, auth, window and logging rows");
  const auto read = read_settings_file(text, builtin_preferences());
  check(read.ok && read.values.size() == 5, "the 5 transferable rows import");
  SettingsStore target(SettingsStore::default_path(root / "b"));
  target.load();
  for (const auto& [key, value] : read.values) target.set_value(key, value);
  std::map<std::string, std::string> again;
  for (const auto& row : target.definitions()) {
    if (target.contains(row.key)) again[row.key] = target.value(row.key);
  }
  check(settings_file_json(again, "2026-12-16T00:00:00Z") == text, "export is byte-stable");

  auto with = [](const std::string& values_json) {
    return "{\"schema\": 1, \"kind\": \"ca-dashboard-settings\", \"values\": {" + values_json + "}}";
  };
  auto bad_hex = read_settings_file(with(R"("ui.theme": "parchment", "ui.accent": "#zzzzzz")"),
                                    builtin_preferences());
  check(!bad_hex.ok && bad_hex.values.empty() && bad_hex.rejected == std::vector<std::string>{"ui.accent"},
        "one bad hex stages nothing and names the key");
  auto outsiders = read_settings_file(
      with(R"("auth.profiles": "x", "server.port": 1, "ui.theme": "obsidian", "nope.key": 1)"),
      builtin_preferences());
  check(outsiders.ok && outsiders.values.size() == 1 && outsiders.ignored == 3,
        "auth, server and unknown keys are ignored and counted");
  auto injection = read_settings_file(with(R"("ui.font_family": "x;}QWidget{")"), builtin_preferences());
  check(!injection.ok, "a style-injecting font family is rejected");
  auto typed = read_settings_file(with(R"("ui.background.enabled": true, "ui.background.dim": 20)"),
                                  builtin_preferences());
  check(typed.ok && typed.values["ui.background.enabled"] == "true" &&
            typed.values["ui.background.dim"] == "20",
        "JSON booleans and numbers import");
  check(!read_settings_file(R"({"schema": 2, "kind": "ca-dashboard-settings", "values": {}})",
                            builtin_preferences()).ok,
        "an unknown schema is refused");
  check(!read_settings_file(R"({"schema": 1, "kind": "other", "values": {}})", builtin_preferences()).ok,
        "another kind is refused");
  check(!read_settings_file(std::string(kSettingsFileMaxBytes + 1, ' '), builtin_preferences()).ok,
        "more than 1 MB is refused");
}

void test_shortcut_text() {
  check(global_shortcut_actions().size() == 15, "15 rebindable global actions");
  check(split_shortcut_keys("F5; Ctrl+R") == std::vector<std::string>{"F5", "Ctrl+R"}, "split two");
  check(split_shortcut_keys("Ctrl+;; Ctrl+K") == std::vector<std::string>{"Ctrl+;", "Ctrl+K"},
        "a semicolon key survives the split");
  check(join_shortcut_keys({"F5", "Ctrl+R"}) == "F5; Ctrl+R", "join");
  check(valid_shortcut_text("") && valid_shortcut_text("Ctrl+Alt+S") &&
            !valid_shortcut_text("A; B; C") && !valid_shortcut_text("Ctrl+\n") &&
            !valid_shortcut_text(std::string(65, 'a')),
        "shortcut text shape");
  check(find_global_shortcut("global.settings") &&
            std::string(find_global_shortcut("global.settings")->default_keys) == "Ctrl+,",
        "settings shortcut default");
  check(screen_shortcut_actions().size() == 3, "3 rebindable Review screen actions");
  check(find_screen_shortcut("review.keep") &&
            std::string(find_screen_shortcut("review.keep")->default_keys) == "k",
        "Review keep default");
  SettingsStore store("unused/preferences/device.json");
  check(store.definition("ui.shortcuts.review.keep") != nullptr, "Review keep is a catalog shortcut");
}

}  // namespace

int main() {
  test_every_row_round_trips();
  test_catalog_rows();
  test_theme_options_round_trip();
  test_transfer();
  test_shortcut_text();
  std::error_code ec;
  fs::remove_all(fs::path("/var/tmp") / ("settings-parity-test-" + std::to_string(::getpid())), ec);
  if (g_failures != 0) {
    std::cerr << "settings_parity_tests: " << g_failures << " failure(s)\n";
    return 1;
  }
  std::cout << "settings_parity_tests: all checks passed\n";
  return 0;
}
