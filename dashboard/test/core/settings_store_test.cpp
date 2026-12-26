// CA-only: the preference catalog and SettingsStore (scopes, coercion, validators, migration
// from the flat native_settings.json, reset, reload, corrupt files, accounts, two instances).

#include <sys/stat.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "core/json/json_util.hpp"
#include "core/preference_catalog.hpp"
#include "core/server_config.hpp"
#include "core/settings_store.hpp"

namespace fs = std::filesystem;
namespace json = rp::dashboard::json_util;
using rp::dashboard::PreferenceDefinition;
using rp::dashboard::PreferenceScope;
using rp::dashboard::PreferenceType;
using rp::dashboard::SettingsStore;

namespace {

int g_failures = 0;

void check(bool ok, const std::string& what) {
  if (!ok) {
    std::cerr << "FAIL: " << what << "\n";
    ++g_failures;
  }
}

std::string slurp(const fs::path& file) {
  std::ifstream in(file, std::ios::binary);
  std::ostringstream out;
  out << in.rdbuf();
  return out.str();
}

void spit(const fs::path& file, const std::string& text) {
  fs::create_directories(file.parent_path());
  std::ofstream(file, std::ios::binary) << text;
}

// The "values" object of a preference file.
std::map<std::string, std::string> stored(const fs::path& file) {
  std::map<std::string, std::string> out;
  json::JsonValue root;
  if (!json::json_parse(slurp(file), root)) return out;
  const json::JsonValue* values = root.find("values");
  if (!values || !values->is_object()) return out;
  for (const auto& [key, value] : *values->as_object()) {
    out[key] = value.is_string() ? value.as_string() : json::json_stringify(value);
  }
  return out;
}

int mode_of(const fs::path& path) {
  struct stat info{};
  if (::stat(path.c_str(), &info) != 0) return -1;
  return static_cast<int>(info.st_mode & 0777);
}

std::vector<std::string> backups(const fs::path& preferences, const std::string& prefix) {
  std::vector<std::string> out;
  std::error_code ec;
  for (const auto& entry : fs::directory_iterator(preferences / "backup", ec)) {
    if (entry.path().filename().string().rfind(prefix, 0) == 0) out.push_back(entry.path().string());
  }
  return out;
}

struct Key {
  const char* name;
  PreferenceScope scope;
  const char* sample;  // a valid, non-default value
};

// Every key the dashboard persisted before the catalog, plus the accounts lane's two.
const std::vector<Key>& keys() {
  constexpr auto D = PreferenceScope::kDevice;
  constexpr auto A = PreferenceScope::kAccount;
  static const std::vector<Key> all = {
      {"window.x", D, "-12"},
      {"window.y", D, "34"},
      {"window.width", D, "1440"},
      {"window.height", D, "900"},
      {"window.maximized", D, "true"},
      {"window.has_pos", D, "true"},
      {"ui.sidebar_collapsed", D, "true"},
      {"ui.task_tray_collapsed", D, "false"},
      {"ui.last_screen", D, "ca-board"},
      {"ui.theme", A, "obsidian"},
      {"ui.font_scale", A, "1.2"},
      {"server.host", D, "localhost"},
      {"server.port", D, "8890"},
      {"server.cpu_job_cap", D, "4"},
      {"server.session_kind", D, "ssh-forwarded"},
      {"server.auto_start", D, "true"},
      {"auth.profiles", D, "lead,partner1"},
      {"auth.last_account", D, "partner1"},
      {"extract.screen_session_v1", A, "v1\ttab=2\nrange=\"1-9\"\\x \x01 end"},
      {"extract.last_browse_dir", D, "/media/clips"},
      {"ca.board.workspace", A, "/work/demo-project"},
      {"ca.terminals.workspace", A, "/work/other-project"},
  };
  return all;
}

void test_catalog() {
  const auto& catalog = rp::dashboard::builtin_preferences();
  check(catalog.size() == keys().size() + rp::dashboard::application_preferences().size(),
        "catalog holds exactly the known keys and the Application Settings rows");
  SettingsStore store("unused/preferences/device.json");
  for (const Key& key : keys()) {
    const auto* row = store.definition(key.name);
    check(row != nullptr, std::string(key.name) + " is in the catalog");
    if (!row) continue;
    check(row->scope == key.scope, std::string(key.name) + " scope");
    check(!row->label.empty(), std::string(key.name) + " has a label");
    const auto standard = rp::dashboard::accept_preference(*row, row->default_value);
    check(standard && *standard == row->default_value,
          std::string(key.name) + " default is valid and canonical");
    const auto sample = rp::dashboard::accept_preference(*row, key.sample);
    check(sample && *sample == key.sample, std::string(key.name) + " sample accepted as is");
  }
  const rp::dashboard::ServerLaunchOptions launch;
  check(store.value("server.host") == launch.host &&
            store.value("server.port") == std::to_string(launch.port) &&
            store.value("server.cpu_job_cap") == std::to_string(launch.cpu_job_cap) &&
            store.value("server.session_kind") == launch.session_kind,
        "server defaults match ServerLaunchOptions");
}

void test_coercion_and_validators() {
  using rp::dashboard::coerce_preference;
  const auto is = [](PreferenceType type, const char* raw, const char* want) {
    const auto got = coerce_preference(type, raw);
    return got && *got == want;
  };
  check(is(PreferenceType::kBool, " YES ", "true") && is(PreferenceType::kBool, "1", "true") &&
            is(PreferenceType::kBool, "On", "true") && is(PreferenceType::kBool, "0", "false") &&
            is(PreferenceType::kBool, "False", "false"),
        "bool coercion");
  check(!coerce_preference(PreferenceType::kBool, "maybe") &&
            !coerce_preference(PreferenceType::kBool, ""),
        "bool rejects other text");
  check(is(PreferenceType::kInt, " 042 ", "42") && is(PreferenceType::kInt, "-7", "-7"),
        "int coercion");
  for (const char* bad : {"", "12px", "1.5", "99999999999", "0x10"}) {
    check(!coerce_preference(PreferenceType::kInt, bad), std::string("int rejects ") + bad);
  }
  check(is(PreferenceType::kDouble, "1.100000", "1.1") && is(PreferenceType::kDouble, "1", "1"),
        "double coercion");
  for (const char* bad : {"", "nan", "inf", "1,5", "1.0x"}) {
    check(!coerce_preference(PreferenceType::kDouble, bad), std::string("double rejects ") + bad);
  }
  check(is(PreferenceType::kString, " as is ", " as is "), "text is kept as is");

  SettingsStore store("unused/preferences/device.json");
  const std::vector<std::pair<const char*, const char*>> invalid = {
      {"window.width", "0"},          {"window.x", "9999999"},
      {"ui.font_scale", "3.0"},       {"ui.font_scale", "0.5"},
      {"ui.theme", "../etc"},         {"ui.last_screen", ""},
      {"ui.sidebar_collapsed", "2"},  {"auth.profiles", "lead,,partner1"},
      // The accounts lane's format: names joined by a bare comma.
      {"auth.profiles", "lead, partner1"}, {"auth.profiles", "lead,"},
      {"auth.profiles", "lead token=x"}, {"auth.last_account", "a b"},
      {"ui.nav_desk", "Review Desk"},  {"ui.nav_desk", "jobs"},
  };
  for (const auto& [key, value] : invalid) {
    check(!store.set_value(key, value), std::string("rejects ") + key + "=" + value);
    check(!store.contains(key), std::string("rejected value is not stored: ") + key);
  }
  for (const char* bad : {"", "a/b", "..", "a.b", "name with space"}) {
    check(!rp::dashboard::valid_account_key(bad), std::string("account key rejects '") + bad + "'");
  }
  check(rp::dashboard::valid_account_key(std::string(64, 'a')) &&
            !rp::dashboard::valid_account_key(std::string(65, 'a')),
        "account key length limit");
}

void test_round_trip(const fs::path& root) {
  const fs::path device = SettingsStore::default_path(root);
  check(device == root / "dashboard" / "preferences" / "device.json", "default path");
  SettingsStore store(device);
  check(!store.load(), "nothing to load on a fresh root");
  check(!fs::exists(device), "loading a fresh root writes no file");
  for (const Key& key : keys()) store.set_string(key.name, key.sample);
  check(store.save(), "save");

  SettingsStore reloaded(device);
  check(reloaded.load(), "reload from disk");
  const auto device_values = stored(device);
  const auto local_values = stored(reloaded.account_path("local"));
  for (const Key& key : keys()) {
    const std::string name = key.name;
    check(reloaded.value(name) == key.sample, name + " round-trips");
    check(reloaded.get_string(name, "?") == key.sample, name + " get_string round-trips");
    const bool account = key.scope == PreferenceScope::kAccount;
    check(local_values.count(name) == (account ? 1U : 0U) &&
              device_values.count(name) == (account ? 0U : 1U),
          name + " is in the file of its scope only");
  }
  check(reloaded.get_int("window.x", 0) == -12 && reloaded.get_bool("window.maximized", false),
        "typed getters");
  check(slurp(device).find("\"schema\": 1") != std::string::npos &&
            slurp(reloaded.account_path("local")).find("\"schema\": 1") != std::string::npos,
        "each file has a schema number");
  check(mode_of(device) == 0600 && mode_of(reloaded.account_path("local")) == 0600, "files 0600");
  check(mode_of(device.parent_path()) == 0700 && mode_of(device.parent_path() / "accounts") == 0700,
        "directories 0700");
  for (const auto& entry : fs::recursive_directory_iterator(device.parent_path())) {
    check(entry.path().extension() != ".tmp", "no .tmp file left");
  }
}

void test_invalid_stored_values_and_unknown_keys(const fs::path& root) {
  const fs::path device = SettingsStore::default_path(root);
  spit(device, R"({"schema": 7, "later": {"a": 1}, "values": {
    "window.width": "wide", "window.height": 700, "window.maximized": true,
    "window.x": [1], "ui.sidebar_collapsed": null,
    "future.list": [1, "two"], "future.flag": false, "future.text": "kept"}})");
  spit(device.parent_path() / "accounts" / "local.json",
       R"({"schema": 1, "values": {"ui.font_scale": "huge", "ui.theme": "a b"}})");
  SettingsStore store(device);
  check(store.load(), "a newer schema still loads");
  check(store.get_int("window.width", 1360) == 1360 && store.value("window.width") == "1360",
        "bad int falls back to the default");
  check(store.get_int("window.height", 0) == 700 && store.get_bool("window.maximized", false),
        "a hand-written JSON number or boolean is read");
  check(store.value("window.x") == "80" && store.value("ui.sidebar_collapsed") == "false",
        "array and null fall back");
  check(store.value("ui.font_scale") == "1" && store.get_string("ui.theme", "velvet") == "velvet",
        "invalid account values fall back");
  check(store.get_string("future.text") == "kept", "unknown key readable");

  store.set_bool("window.has_pos", true);
  check(store.save(), "save over a newer file");
  const std::string text = slurp(device);
  const auto values = stored(device);
  check(values.at("future.list") == "[1,\"two\"]" && values.at("future.flag") == "false" &&
            values.at("future.text") == "kept",
        "unknown values are written back with their JSON types");
  check(values.at("window.width") == "wide", "an invalid value is not silently dropped");
  check(text.find("\"schema\": 7") != std::string::npos && text.find("\"later\"") != std::string::npos,
        "a newer schema number and unknown members survive");
}

std::string legacy_json() {
  // As the old store wrote it: one flat object of strings.
  return R"({
  "auth.last_account": "partner1",
  "auth.profiles": "lead,partner1",
  "ca.board.workspace": "/work/demo-project",
  "ca.terminals.workspace": "/work/other-project",
  "extract.last_browse_dir": "/media/clips",
  "extract.screen_session_v1": "v1\ttab=2\nrange=\"1-9\"\\x \u0001 end",
  "server.auto_start": "true",
  "server.cpu_job_cap": "4",
  "server.host": "localhost",
  "server.port": "8890",
  "server.session_kind": "ssh-forwarded",
  "someone.elses.key": "still here",
  "ui.font_scale": "1.200000",
  "ui.last_screen": "ca-board",
  "ui.sidebar_collapsed": "true",
  "ui.task_tray_collapsed": "false",
  "ui.theme": "obsidian",
  "window.has_pos": "true",
  "window.height": "900",
  "window.maximized": "true",
  "window.width": "1440",
  "window.x": "-12",
  "window.y": "34"
}
)";
}

void check_migrated(SettingsStore& store, const std::string& when) {
  for (const Key& key : keys()) {
    check(store.value(key.name) == key.sample, when + ": " + key.name + " kept");
  }
  check(store.get_string("someone.elses.key") == "still here", when + ": unknown key kept");
}

void test_migration(const fs::path& root) {
  const fs::path dashboard = root / "dashboard";
  const fs::path device = SettingsStore::default_path(root);
  const fs::path preferences = device.parent_path();
  const std::string layout = "[layout]\nwindow\\width=1440\n";
  spit(dashboard / "native_settings.json", legacy_json());
  spit(dashboard / "layout.ini", layout);

  SettingsStore store(device);
  check(store.load(), "migration loads");
  check_migrated(store, "after migration");
  check(slurp(dashboard / "native_settings.json") == legacy_json() &&
            slurp(dashboard / "layout.ini") == layout,
        "originals are left in place");
  const auto legacy_backup = backups(preferences, "native_settings.json.pre-migration");
  const auto layout_backup = backups(preferences, "layout.ini.pre-migration");
  check(legacy_backup.size() == 1 && slurp(legacy_backup.front()) == legacy_json(),
        "native_settings.json backed up");
  check(layout_backup.size() == 1 && slurp(layout_backup.front()) == layout, "layout.ini backed up");
  check(mode_of(legacy_backup.front()) == 0600 && mode_of(preferences / "backup") == 0700,
        "backup permissions");
  check(stored(store.account_path("local")).count("ui.theme") == 1 &&
            stored(device).count("ui.theme") == 0 && stored(device).count("window.x") == 1,
        "values are split by scope");

  // Idempotent: a second start neither backs up again nor brings old values back.
  store.set_string("ui.theme", "parchment");
  store.set_int("window.width", 1000);
  check(store.save(), "save after migration");
  SettingsStore again(device);
  check(again.load(), "second start");
  check(again.get_string("ui.theme") == "parchment" && again.get_int("window.width", 0) == 1000,
        "second start keeps the newer values");
  check(backups(preferences, "native_settings.json").size() == 1, "no second backup");

  // Interrupted after local.json and before device.json: it runs again, and what local.json
  // already holds wins over the old file.
  fs::remove(device);
  SettingsStore resumed(device);
  check(resumed.load(), "resumed migration");
  check(fs::exists(device), "resumed migration writes device.json");
  check(resumed.get_string("ui.theme") == "parchment", "local.json is not overwritten");
  check(resumed.get_int("window.width", 0) == 1440, "device values come back from the old file");
}

void test_migration_that_cannot_complete(const fs::path& root) {
  const fs::path dashboard = root / "dashboard";
  const fs::path device = SettingsStore::default_path(root);
  const fs::path preferences = device.parent_path();
  spit(dashboard / "native_settings.json", legacy_json());
  spit(preferences / "backup", "a file where the backup directory should be");

  SettingsStore store(device);
  check(store.load(), "old values are shown when the backup cannot be written");
  check_migrated(store, "failed migration");
  store.set_string("ui.theme", "parchment");
  check(!store.save(), "save reports the failure");
  check(!fs::exists(device), "device.json is not written, so the migration stays due");

  fs::remove(preferences / "backup");
  check(store.save(), "save completes the migration once it can");
  SettingsStore next(device);
  check(next.load(), "load after the late migration");
  check(next.get_string("ui.theme") == "parchment", "the change made meanwhile is kept");
  check(next.get_int("window.width", 0) == 1440 &&
            next.get_string("someone.elses.key") == "still here",
        "and so are the old values");
  check(backups(preferences, "native_settings.json").size() == 1, "one backup");
}

// Reading a directory fails for every user, root included, so it stands in for a file that
// cannot be read.
void test_unreadable_sources(const fs::path& root) {
  {
    const fs::path base = root / "layout";
    spit(base / "dashboard" / "native_settings.json", legacy_json());
    fs::create_directories(base / "dashboard" / "layout.ini");
    SettingsStore store(SettingsStore::default_path(base));
    check(store.load(), "unreadable layout.ini: migration still runs");
    check_migrated(store, "unreadable layout.ini");
    store.set_string("ui.theme", "parchment");
    check(store.save(), "unreadable layout.ini: save works");
    SettingsStore next(store.path());
    check(next.load() && next.get_string("ui.theme") == "parchment",
          "unreadable layout.ini: the change is kept");
  }
  {
    const fs::path base = root / "legacy";
    const fs::path legacy = base / "dashboard" / "native_settings.json";
    const fs::path device = SettingsStore::default_path(base);
    fs::create_directories(legacy);
    SettingsStore store(device);
    check(store.load() && store.value("ui.theme") == "velvet", "unreadable old file: defaults");
    store.set_string("ui.theme", "parchment");
    check(store.save() && store.set_account("lead") && store.set_account("local"),
          "unreadable old file: save and account switches work");
    SettingsStore next(device);
    check(next.load() && next.get_string("ui.theme") == "parchment",
          "unreadable old file: the change survives a restart");
    check(backups(device.parent_path(), "native_settings").empty(), "nothing to back up yet");

    // Once it can be read, the values not set since come across.
    fs::remove(legacy);
    spit(legacy, legacy_json());
    SettingsStore later(device);
    check(later.load(), "load after the old file became readable");
    check(later.get_string("ui.theme") == "parchment", "the newer value wins over the old one");
    check(later.get_int("window.width", 0) == 1440 && later.value("ui.font_scale") == "1.2" &&
              later.get_string("someone.elses.key") == "still here",
          "the other old values arrive");
    check(backups(device.parent_path(), "native_settings.json.pre-migration").size() == 1 &&
              slurp(legacy) == legacy_json(),
          "backed up first, and left in place");
    later.reset_to_default("window.width");
    check(later.save(), "save after the late migration");
    SettingsStore last(device);
    check(last.load() && !last.contains("window.width"), "it does not run again");
  }
  {
    const fs::path base = root / "local";
    const fs::path device = SettingsStore::default_path(base);
    const fs::path local = device.parent_path() / "accounts" / "local.json";
    spit(base / "dashboard" / "native_settings.json", legacy_json());
    fs::create_directories(local);
    for (int i = 0; i < 5; ++i) {
      SettingsStore store(device);
      check(store.load() && store.get_int("window.width", 0) == 1440,
            "unreadable local.json: device values migrate");
      if (i == 0) store.reset_to_default("window.x");
      check(!store.contains("window.x"), "unreadable local.json: a reset device value stays reset");
      store.set_int("window.height", 700 + i);
      check(store.save(), "unreadable local.json: device saves work");
    }
    check(backups(device.parent_path(), "native_settings.json").size() == 1,
          "unreadable local.json: one backup however often it is tried");
    fs::remove(local);
    SettingsStore later(device);
    check(later.load() && later.get_string("ui.theme") == "obsidian" &&
              later.get_int("window.height", 0) == 704 && !later.contains("window.x"),
          "the account values arrive once local.json can be written");
  }
  {
    // The new account file cannot be written: the migration stays due, with one backup.
    const fs::path base = root / "unwritable";
    const fs::path device = SettingsStore::default_path(base);
    spit(base / "dashboard" / "native_settings.json", legacy_json());
    spit(base / "dashboard" / "layout.ini", "[layout]\n");
    fs::create_directories(device.parent_path());
    fs::create_symlink("missing/target", device.parent_path() / "accounts");
    SettingsStore store(device);
    store.load();
    for (int i = 0; i < 20; ++i) {
      store.set_int("window.height", 500 + i);
      check(!store.save(), "save reports that the migration cannot be written");
    }
    check(backups(device.parent_path(), "native_settings.json").size() == 1 &&
              backups(device.parent_path(), "layout.ini").size() == 1,
          "retries do not pile up identical backups");
  }
}

void test_deep_nesting(const fs::path& root) {
  const fs::path device = SettingsStore::default_path(root);
  const std::string deep =
      "{\"a\":" + std::string(20000, '[') + std::string(20000, ']') + "}";
  spit(root / "dashboard" / "native_settings.json", deep);
  for (int start = 0; start < 2; ++start) {
    SettingsStore store(device);
    check(store.load() && !store.contains("a"), "a deeply nested old file gives defaults");
  }
  check(fs::file_size(device) < 1024, "and is not copied into device.json");
  check(backups(device.parent_path(), "native_settings.json.pre-migration").size() == 1,
        "and is backed up once");

  spit(device, "{\"schema\": 1, \"values\": {\"a\": " + std::string(20000, '[') +
                   std::string(20000, ']') + "}}");
  SettingsStore store(device);
  check(!store.load(), "a deeply nested device file is corrupt");
  check(backups(device.parent_path(), "device.json.corrupt").size() == 1, "and is backed up");

  // Brackets inside text do not count.
  const std::string brackets = std::string(100, '[') + "\\\"" + std::string(100, '{');
  store.set_string("extract.screen_session_v1", brackets);
  check(store.save(), "save text full of brackets");
  SettingsStore next(device);
  next.load();
  check(next.value("extract.screen_session_v1") == brackets, "text full of brackets round-trips");
}

void test_unreadable_account(const fs::path& root) {
  const fs::path device = SettingsStore::default_path(root);
  SettingsStore store(device);
  store.load();
  store.set_string("ui.theme", "obsidian");
  store.save();
  fs::create_directories(store.account_path("lead"));

  check(store.set_account("lead") && store.value("ui.theme") == "velvet",
        "an unreadable account file shows defaults");
  check(store.save(), "nothing to write to it is not a failure");
  check(store.set_account("lead2") && store.account() == "lead2", "and does not hold the store");

  check(store.set_account("lead"), "back to the unreadable account");
  store.set_string("ca.board.workspace", "/work/lead-project");
  store.set_int("window.width", 1234);
  check(!store.save(), "a change that cannot be written is reported");
  check(store.set_account("lead2"), "the next person still gets their own settings");
  check(store.value("ca.board.workspace").empty() && store.get_string("ui.theme") == "obsidian" &&
            store.get_int("window.width", 0) == 1234,
        "without the previous account's values");
  check(fs::is_directory(store.account_path("lead")), "the unreadable file is left alone");

  // A failure that may pass still keeps the account and its changes.
  const fs::path lead2 = store.account_path("lead2");
  const fs::path accounts = lead2.parent_path();
  const fs::path aside = accounts.parent_path() / "accounts.aside";
  store.set_string("ui.theme", "parchment");
  fs::rename(accounts, aside);
  fs::create_symlink("missing/target", accounts);
  check(!store.set_account("local") && store.account() == "lead2" &&
            store.get_string("ui.theme") == "parchment",
        "an unwritable account file keeps the account");
  fs::remove(accounts);
  fs::rename(aside, accounts);
  check(store.set_account("local") && stored(lead2).at("ui.theme") == "parchment",
        "and saves it once it can");

  std::vector<std::string> switched;
  const int id = store.subscribe_account([&](const std::string& key) { switched.push_back(key); });
  store.set_account("partner1");  // seeded from local: no value changes
  store.set_account("partner1");
  check(switched == std::vector<std::string>{"partner1"}, "a switch is announced once");
  store.unsubscribe(id);
  store.set_account("local");
  check(switched.size() == 1, "unsubscribe from account switches");
}

void test_unknown_key_scope(const fs::path& root) {
  const fs::path device = SettingsStore::default_path(root);
  const fs::path lead = device.parent_path() / "accounts" / "lead.json";
  spit(lead, R"({"schema": 1, "values": {"x.pref": "from-lead"}})");
  SettingsStore store(device);
  store.load();
  store.set_account("lead2");
  store.set_string("x.pref", "from-lead2");
  store.save();
  store.set_account("partner1");
  const std::string seen = store.get_string("x.pref");
  store.set_account("lead");
  check(store.get_string("x.pref") == seen && seen == "from-lead2" &&
            store.scope_of("x.pref") == PreferenceScope::kDevice,
        "a key with no row is device scope whatever the account holds");
  store.set_string("ui.theme", "obsidian");
  store.save();
  check(stored(lead).at("x.pref") == "from-lead", "the account file keeps what it held");
}

void test_corrupt_files(const fs::path& root) {
  {
    const fs::path base = root / "legacy";
    spit(base / "dashboard" / "native_settings.json", "{corrupt");
    const fs::path device = SettingsStore::default_path(base);
    SettingsStore store(device);
    check(store.load() && store.value("ui.theme") == "velvet" && store.size() == 0,
          "corrupt old file: defaults");
    check(backups(device.parent_path(), "native_settings.json.pre-migration").size() == 1 &&
              slurp(base / "dashboard" / "native_settings.json") == "{corrupt",
          "corrupt old file: backed up and left in place");
    check(fs::exists(device), "corrupt old file: migration is done");
  }
  {
    const fs::path base = root / "device";
    const fs::path device = SettingsStore::default_path(base);
    spit(base / "dashboard" / "native_settings.json", legacy_json());
    spit(device, "{\"schema\": 1, \"values\"");
    SettingsStore store(device);
    check(!store.load(), "corrupt device file returns false");
    check(store.get_int("window.width", 1360) == 1360, "corrupt device file: defaults");
    const auto saved = backups(device.parent_path(), "device.json.corrupt");
    check(saved.size() == 1 && slurp(saved.front()) == "{\"schema\": 1, \"values\"",
          "corrupt device file is backed up");
    SettingsStore next(device);
    check(next.load() && next.get_int("window.width", 1360) == 1360,
          "the old flat file is not brought back over a lost device.json");

    spit(next.account_path("local"), "[]");
    check(next.load() && next.value("ui.theme") == "velvet", "corrupt account file: defaults");
    check(backups(device.parent_path(), "account-local.json.corrupt").size() == 1,
          "corrupt account file is backed up");

    spit(device, "damaged while running");
    next.set_int("window.width", 1234);
    check(next.save() && stored(device).at("window.width") == "1234", "save repairs a damaged file");
    check(backups(device.parent_path(), "device.json.corrupt").size() == 2, "after backing it up");
  }
}

void test_reset_reload_subscribers_session(const fs::path& root) {
  const fs::path device = SettingsStore::default_path(root);
  SettingsStore store(device);
  store.load();
  std::vector<std::string> seen;
  const int id = store.subscribe(
      [&](const std::string& key, const std::string& value) { seen.push_back(key + "=" + value); });
  store.set_string("ui.theme", "obsidian");
  store.set_string("ui.theme", "obsidian");
  store.set_string("ui.font_scale", "1.000000");  // the default, not yet stored
  check(seen == std::vector<std::string>{"ui.theme=obsidian"},
        "subscribers hear effective changes once");
  store.save();

  seen.clear();
  store.reset_to_default("ui.theme");
  check(store.value("ui.theme") == "velvet" && !store.contains("ui.theme"), "reset to default");
  check(seen == std::vector<std::string>{"ui.theme=velvet"}, "reset is announced");
  check(store.save() && stored(store.account_path("local")).count("ui.theme") == 0,
        "reset is persisted");

  store.set_int("window.width", 1500);
  store.save();
  spit(device, R"({"schema": 1, "values": {"window.width": "1600"}})");
  store.set_int("window.height", 999);  // unsaved
  seen.clear();
  check(store.reload(), "reload");
  check(store.get_int("window.width", 0) == 1600 && store.get_int("window.height", 860) == 860,
        "reload takes the disk and drops unsaved changes");
  check(seen.size() == 2, "reload announces both differences");

  store.define({"session.peek", PreferenceScope::kSession, PreferenceType::kBool, "false", {},
                "Peek"});
  seen.clear();
  store.set_bool("session.peek", true);
  check(store.get_bool("session.peek", false) && seen.size() == 1, "session value held");
  check(store.save() && slurp(device).find("session.peek") == std::string::npos &&
            slurp(store.account_path("local")).find("session.peek") == std::string::npos,
        "session values are never written");
  SettingsStore other(device);
  other.load();
  check(!other.contains("session.peek"), "and do not reach another instance");

  store.unsubscribe(id);
  seen.clear();
  store.set_string("ui.theme", "parchment");
  check(seen.empty(), "unsubscribe");
}

void test_accounts(const fs::path& root) {
  const fs::path device = SettingsStore::default_path(root);
  SettingsStore store(device);
  store.load();
  check(store.account() == "local", "starts on local");
  store.set_string("ui.theme", "obsidian");
  store.set_string("ca.board.workspace", "/work/demo-project");
  store.set_int("window.width", 1500);  // nothing saved yet: set_account saves first

  std::map<std::string, std::string> seen;
  store.subscribe([&](const std::string& key, const std::string& value) { seen[key] = value; });
  for (const char* bad : {"", "../lead", "a/b", "lead.json"}) {
    check(!store.set_account(bad) && store.account() == "local",
          std::string("set_account rejects '") + bad + "'");
  }
  check(store.account_path("../x").empty(), "no path for an invalid key");

  check(store.set_account("lead"), "switch to lead");
  check(store.account_path("lead") == device.parent_path() / "accounts" / "lead.json" &&
            fs::exists(store.account_path("lead")) && fs::exists(store.account_path("local")),
        "lead is seeded from local, which stays");
  check(store.get_string("ui.theme") == "obsidian" && seen.empty(),
        "a seeded account has local's values: nothing to announce");
  check(mode_of(store.account_path("lead")) == 0600, "seeded file is 0600");

  store.set_string("ui.theme", "parchment");
  store.set_string("ca.board.workspace", "/work/lead-project");
  seen.clear();
  check(store.set_account("local"), "back to local");
  check(store.get_string("ui.theme") == "obsidian" && seen.count("ui.theme") &&
            seen["ui.theme"] == "obsidian" && seen["ca.board.workspace"] == "/work/demo-project",
        "switching announces what changed");
  check(stored(store.account_path("lead")).at("ui.theme") == "parchment",
        "the account left behind was saved");
  check(seen.count("window.width") == 0 && store.get_int("window.width", 0) == 1500,
        "device values do not move with the account");

  check(store.set_account("lead") && store.get_string("ui.theme") == "parchment",
        "an existing account file is not seeded again");
  store.reset_to_default("ui.theme");
  check(store.set_account("partner1"), "switch to a new account");
  check(store.get_string("ui.theme") == "obsidian", "partner1 is seeded from local, not from lead");
  check(store.set_account("lead") && !store.contains("ui.theme"),
        "a reset in one account does not bring local's value back");

  SettingsStore restarted(device);
  restarted.load();
  check(restarted.account() == "local" && restarted.get_string("ui.theme") == "obsidian",
        "a restart begins on local until the identity is set");

  // Before any local.json exists, a new account starts from defaults.
  SettingsStore fresh(SettingsStore::default_path(root / "fresh"));
  check(fresh.set_account("lead2") && fresh.value("ui.theme") == "velvet", "no local to seed from");

  // Upgrading and logging in before anything else still carries the old values over.
  const fs::path upgraded = root / "upgraded";
  spit(upgraded / "dashboard" / "native_settings.json", legacy_json());
  SettingsStore early(SettingsStore::default_path(upgraded));
  check(early.set_account("lead") && early.get_string("ui.theme") == "obsidian",
        "set_account migrates first");
}

void test_two_instances(const fs::path& root) {
  const fs::path device = SettingsStore::default_path(root);
  SettingsStore first(device);
  first.set_string("ui.theme", "velvet");
  first.set_int("window.width", 1360);
  first.set_string("server.host", "127.0.0.1");
  first.save();
  first.load();
  SettingsStore second(device);
  second.load();

  second.set_string("ui.theme", "obsidian");
  second.set_string("server.host", "localhost");
  second.set_string("extract.last_browse_dir", "/media/clips");
  check(second.save(), "second saves");
  first.set_int("window.width", 1600);
  first.set_string("ui.theme", "velvet");  // what it already holds: not a change
  check(first.save(), "first saves");

  SettingsStore result(device);
  result.load();
  check(result.get_string("ui.theme") == "obsidian" &&
            result.get_string("server.host") == "localhost" &&
            result.get_string("extract.last_browse_dir") == "/media/clips",
        "the other instance's changes survive");
  check(result.get_int("window.width", 0) == 1600, "and this one's change is there");
  check(first.get_string("server.host") == "127.0.0.1" && first.get_string("ui.theme") == "velvet",
        "a save does not change what this instance holds");
  std::map<std::string, std::string> heard;
  const int id = first.subscribe(
      [&](const std::string& key, const std::string& value) { heard[key] = value; });
  first.reload();
  check(heard["ui.theme"] == "obsidian" && heard["server.host"] == "localhost" &&
            first.get_string("server.host") == "localhost",
        "reload picks up the other's values and announces them, after a save too");
  first.unsubscribe(id);

  second.remove("server.host");
  second.save();
  first.set_int("window.height", 900);
  first.save();
  result.load();
  check(!result.contains("server.host"), "a removal by one is not undone by the other");

  first.set_string("ui.theme", "velvet");  // now differs from what it reloaded
  first.save();
  result.load();
  check(result.get_string("ui.theme") == "velvet", "for the same key the last change wins");
}

}  // namespace

int main() {
  const fs::path root =
      fs::temp_directory_path() / ("ca_settings_store_test_" + std::to_string(::getpid()));
  fs::remove_all(root);

  test_catalog();
  test_coercion_and_validators();
  test_round_trip(root / "round_trip");
  test_invalid_stored_values_and_unknown_keys(root / "invalid");
  test_migration(root / "migration");
  test_migration_that_cannot_complete(root / "blocked");
  test_unreadable_sources(root / "unreadable");
  test_deep_nesting(root / "deep");
  test_unreadable_account(root / "unreadable_account");
  test_unknown_key_scope(root / "unknown_scope");
  test_corrupt_files(root / "corrupt");
  test_reset_reload_subscribers_session(root / "reset");
  test_accounts(root / "accounts");
  test_two_instances(root / "two");

  fs::remove_all(root);
  if (g_failures == 0) {
    std::cout << "settings_store_tests: all checks passed\n";
    return 0;
  }
  std::cerr << "settings_store_tests: " << g_failures << " failure(s)\n";
  return 1;
}
