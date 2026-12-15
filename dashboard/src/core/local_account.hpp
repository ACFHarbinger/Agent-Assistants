#pragma once

// Local accounts for the dashboard on this machine. No server and no cloud.
// A password is optional; when one is set only a salted hash is stored.
// Each account has its own settings file and layout. Device and project
// settings stay in the shared store. The catalog key is never read into
// these records.

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace rp::dashboard {

class SettingsStore;

enum class CatalogKeyStatus { kMissing, kInvalid, kReady };

// Reads the key file only to check that it is a regular 32-byte file.
// The bytes are discarded. Nothing about the contents is returned or logged.
CatalogKeyStatus inspect_catalog_key(const std::filesystem::path& path);

// catalog.key under RP_PROVENANCE_HOME, else under ~/RoguePlay-Data/provenance,
// else under the machine catalog on the datasets drive. Empty when none of
// those homes is set.
std::filesystem::path catalog_key_path();

// The catalog opens on its own only when this account may use it and the key
// file is ready. Access off stays locked even if the key file is ready.
bool catalog_auto_unlocks(bool catalog_access, CatalogKeyStatus key);

// Hex SHA-256 of `data`. Used for the optional password hash.
std::string sha256_hex(std::string_view data);

struct LocalAccount {
  std::string id;
  std::string name;
  bool catalog_access = false;
  bool has_password = false;
  // The first account on a machine takes the settings that were already there.
  bool adopt_settings = false;
};

enum class AccountStatus { kOk, kBadName, kExists, kUnknown, kBadPassword, kIo };

struct AccountResult {
  AccountStatus status = AccountStatus::kIo;
  LocalAccount account;
};

// <data_root>/dashboard/local-accounts.json, mode 0600. Names only, plus a
// salt and hash when a password was set. Never a password and never a key.
class LocalAccountStore {
 public:
  explicit LocalAccountStore(std::filesystem::path data_root);

  const std::filesystem::path& data_root() const { return data_root_; }
  const std::vector<LocalAccount>& accounts() const { return accounts_; }
  const std::string& last_id() const { return last_id_; }
  bool broken() const { return broken_; }

  const LocalAccount* find(const std::string& id) const;

  // The first account gets catalog access and adopts existing settings.
  // A later account starts with catalog access off and empty settings.
  AccountResult create(const std::string& name, const std::string& password);
  AccountResult sign_in(const std::string& name, const std::string& password);
  bool set_catalog_access(const std::string& id, bool enabled);

 private:
  struct Secret {
    std::string salt_hex;
    std::string hash_hex;
  };

  bool load();
  bool save();
  bool remember_last(const std::string& id);

  std::filesystem::path data_root_;
  std::filesystem::path file_;
  std::vector<LocalAccount> accounts_;
  std::vector<Secret> secrets_;
  std::string last_id_;
  bool broken_ = false;
};

// <data_root>/dashboard/accounts/<id>/layout.ini
std::filesystem::path account_layout_path(const std::filesystem::path& data_root,
                                          const std::string& account_id);

// Points `settings` at this account. The first account copies the settings
// that were already on the machine. Any other account starts empty, so it
// does not see the first account's theme, nav, or defaults. Device keys
// (server, window, project) stay where they are.
bool bind_account_settings(SettingsStore& settings, const LocalAccount& account);

}  // namespace rp::dashboard
