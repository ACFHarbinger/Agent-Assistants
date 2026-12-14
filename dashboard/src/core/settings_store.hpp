#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/json/json_util.hpp"
#include "core/preference_catalog.hpp"

namespace rp::dashboard {

// Qt-free persistent dashboard preferences, typed by core/preference_catalog.
//
//   <data_root>/dashboard/preferences/device.json          DEVICE keys (and unknown ones)
//   <data_root>/dashboard/preferences/accounts/<key>.json  ACCOUNT keys, one file per account
//
// Each file is {"schema": 1, "values": {...}}, written atomically with mode 0600 in 0700
// directories. SESSION keys stay in memory. Members and values this build does not know are
// written back as they were.
//
// Two dashboards may share the files (--new-instance): save() takes a lock, re-reads the file
// and applies only the keys this instance changed, so it cannot undo the other's changes to
// other keys. For the same key the last save wins. Setting a key to the value this instance
// already holds is not a change. An instance sees the other's changes after reload().
//
// The first load() of a root that has no device.json migrates the old flat
// dashboard/native_settings.json: that file and layout.ini are copied to preferences/backup/,
// the values are copied into device.json and accounts/local.json, and the originals stay.
// device.json is written last, so an interrupted migration runs again; values already in
// local.json then win over the old file's. If the old file or local.json cannot be read,
// device.json is written without them and marked, and a later load() copies them in (values
// saved meanwhile win). Files nested deeper than a preference file can be are corrupt.
class SettingsStore {
 public:
  // The effective value after a change: the stored one when valid, else the default ("" for
  // a key outside the catalog that was removed).
  using ChangeCallback = std::function<void(const std::string& key, const std::string& value)>;
  using AccountCallback = std::function<void(const std::string& account)>;

  static constexpr int kSchemaVersion = 1;
  static constexpr const char* kLocalAccount = "local";  // when no accounts exist

  // `device_file` is default_path(root) in the dashboard. Any other file name is a store of
  // its own, with its accounts beside it and no migration.
  explicit SettingsStore(std::filesystem::path device_file);

  const std::filesystem::path& path() const { return path_; }

  // Migrates if due, then reads both files, dropping unsaved changes. Returns true if the
  // device file was read; a missing or corrupt one leaves defaults and returns false. A corrupt
  // file is moved to backup/.
  bool load();

  // Atomically persists this instance's changes. False if a file could not be written, or if
  // a due migration has still not completed (the old file is then left to be tried again).
  bool save() const;

  // The stored value when present and valid for the key, else `fallback`.
  std::string get_string(const std::string& key, std::string_view fallback = "") const;
  int get_int(const std::string& key, int fallback = 0) const;
  bool get_bool(const std::string& key, bool fallback = false) const;

  // A value the catalog rejects is not stored.
  void set_string(const std::string& key, std::string value);
  void set_int(const std::string& key, int value);
  void set_bool(const std::string& key, bool value);
  void remove(const std::string& key);
  bool contains(const std::string& key) const;
  size_t size() const;

  static std::filesystem::path default_path(const std::filesystem::path& data_root);

  // ---- Catalog -------------------------------------------------------------------------
  void define(PreferenceDefinition definition);  // adds or replaces one row
  const PreferenceDefinition* definition(const std::string& key) const;
  const std::vector<PreferenceDefinition>& definitions() const { return catalog_; }
  PreferenceScope scope_of(const std::string& key) const;

  // The effective value as canonical text.
  std::string value(const std::string& key) const;
  // set_string that says whether the value was accepted.
  bool set_value(const std::string& key, std::string_view raw);
  void reset_to_default(const std::string& key) { remove(key); }
  // load(), then tell subscribers what changed.
  bool reload();

  // ---- Accounts ------------------------------------------------------------------------
  // Saves, then switches the ACCOUNT scope to `key` and tells subscribers what changed. An
  // account with no file starts from a copy of accounts/local.json. False (nothing changed) for
  // a key that is not [A-Za-z0-9_-]{1,64} or when the current account's changes could not be
  // written. An account file that cannot be read never holds the store: it shows defaults, is
  // not overwritten, and is left even though changes made on it are lost.
  bool set_account(const std::string& key);
  const std::string& account() const { return account_key_; }
  // The account's file; empty for an invalid key.
  std::filesystem::path account_path(const std::string& key) const;

  int subscribe(ChangeCallback callback);
  // Called after every account switch, also one that changes no value.
  int subscribe_account(AccountCallback callback);
  void unsubscribe(int id);  // either kind

 private:
  struct Layer {
    std::map<std::string, json_util::JsonValue> values;
    std::set<std::string> dirty;  // set or removed here since the last load or save
  };

  Layer& layer_for(const std::string& key);
  const json_util::JsonValue* find(const std::string& key) const;
  std::optional<std::string> valid_text(const std::string& key) const;
  std::map<std::string, std::string> snapshot() const;
  void notify_changes(const std::map<std::string, std::string>& before) const;
  void notify(const std::string& key) const;

  bool migration_due() const;
  // Under the lock; false when the first migration has to be tried again before any save.
  bool migrate(bool retry_pending) const;
  bool save_layer(Layer& layer, const std::filesystem::path& file, bool create_empty) const;
  bool read_layer(Layer& layer, const std::filesystem::path& file) const;
  std::filesystem::path backup_dir() const;
  std::string corrupt_name(const std::filesystem::path& file) const;  // its backup's name
  bool standard_layout() const;

  std::filesystem::path path_;
  std::filesystem::path accounts_dir_;
  std::string account_key_ = kLocalAccount;
  std::vector<PreferenceDefinition> catalog_;
  // save() is const for existing callers; it clears the dirty marks.
  mutable Layer device_;
  mutable Layer account_;
  Layer session_;
  std::vector<std::pair<int, ChangeCallback>> subscribers_;
  std::vector<std::pair<int, AccountCallback>> account_subscribers_;
  int next_subscriber_ = 1;
};

}  // namespace rp::dashboard
