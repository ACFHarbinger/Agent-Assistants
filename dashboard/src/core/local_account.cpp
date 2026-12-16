#include "core/local_account.hpp"

#include <cerrno>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <utility>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include "core/json/json_util.hpp"
#include "core/local_account_detail.hpp"
#include "core/preference_catalog.hpp"
#include "core/settings_store.hpp"

namespace rp::dashboard {
namespace {

namespace fs = std::filesystem;
using detail_local_account::wipe;
using json_util::JsonArray;
using json_util::JsonObject;
using json_util::JsonValue;


constexpr std::size_t kSaltBytes = 16;
// "local" belongs to the pre-login SettingsStore. Keep any existing user
// named "local" in a separate account file without changing their login id.
constexpr const char* kNamedLocal = "__dashboard_local__";

std::string to_hex(const unsigned char* data, std::size_t size) {
  std::ostringstream out;
  out << std::hex << std::setfill('0');
  for (std::size_t i = 0; i < size; ++i) {
    out << std::setw(2) << static_cast<unsigned>(data[i]);
  }
  return out.str();
}

bool from_hex(std::string_view hex, std::string& out) {
  if (hex.size() % 2 != 0) return false;
  out.clear();
  out.reserve(hex.size() / 2);
  auto nibble = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  };
  for (std::size_t i = 0; i < hex.size(); i += 2) {
    const int hi = nibble(hex[i]);
    const int lo = nibble(hex[i + 1]);
    if (hi < 0 || lo < 0) return false;
    out.push_back(static_cast<char>((hi << 4) | lo));
  }
  return true;
}

bool random_bytes(unsigned char* out, std::size_t size) {
  const int fd = ::open("/dev/urandom", O_RDONLY | O_CLOEXEC);
  if (fd < 0) return false;
  std::size_t got = 0;
  while (got < size) {
    const ssize_t n = ::read(fd, out + got, size - got);
    if (n < 0) {
      if (errno == EINTR) continue;
      ::close(fd);
      return false;
    }
    if (n == 0) {
      ::close(fd);
      return false;
    }
    got += static_cast<std::size_t>(n);
  }
  ::close(fd);
  return true;
}

// A second dashboard (--new-instance) can have an outdated account list. Hold
// the same lock across the refresh and atomic save, even for a last-login update.
class AccountLock {
 public:
  explicit AccountLock(const fs::path& file) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    if (ec) return;
    fd_ = ::open((file.string() + ".lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd_ < 0) return;
    while (::flock(fd_, LOCK_EX) != 0) {
      if (errno == EINTR) continue;
      ::close(fd_);
      fd_ = -1;
      break;
    }
  }
  ~AccountLock() {
    if (fd_ >= 0) ::close(fd_);
  }
  AccountLock(const AccountLock&) = delete;
  AccountLock& operator=(const AccountLock&) = delete;
  bool acquired() const { return fd_ >= 0; }

 private:
  int fd_ = -1;
};

bool write_private(const fs::path& file, const std::string& payload) {
  std::error_code ec;
  fs::create_directories(file.parent_path(), ec);
  if (ec) return false;
  ::chmod(file.parent_path().c_str(), 0700);
  std::string tmp = file.string() + ".tmp.XXXXXX";
  const int fd = ::mkostemp(tmp.data(), O_CLOEXEC);
  if (fd < 0) return false;
  const char* ptr = payload.data();
  std::size_t left = payload.size();
  while (left > 0) {
    const ssize_t n = ::write(fd, ptr, left);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) {
      ::close(fd);
      ::unlink(tmp.c_str());
      return false;
    }
    ptr += n;
    left -= static_cast<std::size_t>(n);
  }
  if (::fsync(fd) != 0) {
    ::close(fd);
    ::unlink(tmp.c_str());
    return false;
  }
  ::close(fd);
  fs::rename(tmp, file, ec);
  if (ec) {
    ::unlink(tmp.c_str());
    return false;
  }
  ::chmod(file.c_str(), 0600);
  return true;
}

std::string read_text(const fs::path& file, bool* ok) {
  std::ifstream in(file, std::ios::binary);
  if (!in) {
    *ok = false;
    return {};
  }
  std::ostringstream out;
  out << in.rdbuf();
  *ok = static_cast<bool>(in) || in.eof();
  return out.str();
}

std::string password_hash(const std::string& salt_raw, const std::string& password) {
  std::string material = salt_raw + password;
  std::string hex = sha256_hex(material);
  wipe(material);
  return hex;
}

bool hashes_match(const std::string& left, const std::string& right) {
  if (left.size() != right.size()) return false;
  unsigned diff = 0;
  for (std::size_t i = 0; i < left.size(); ++i) {
    diff |= static_cast<unsigned char>(left[i]) ^ static_cast<unsigned char>(right[i]);
  }
  return diff == 0;
}

const JsonValue* field(const JsonValue& object, const char* key) {
  return object.find(key);
}

}  // namespace

namespace {

bool migrate_layout(const fs::path& data_root, const std::string& account_id, bool& copied) {
  const fs::path dest = account_layout_path(data_root, account_id);
  const fs::path src = data_root / "dashboard" / "layout.ini";
  std::error_code ec;
  if (fs::exists(dest, ec)) return fs::is_regular_file(dest, ec);
  if (ec) return false;
  if (!fs::exists(src, ec)) return !ec;
  if (!fs::is_regular_file(src, ec)) return false;
  bool ok = false;
  const std::string layout = read_text(src, &ok);
  copied = ok && write_private(dest, layout);
  return copied;
}

}  // namespace

LocalAccountStore::LocalAccountStore(fs::path data_root)
    : data_root_(std::move(data_root)),
      file_(data_root_ / "dashboard" / "local-accounts.json") {
  if (!load()) broken_ = true;
}

const LocalAccount* LocalAccountStore::find(const std::string& id) const {
  for (const auto& account : accounts_) {
    if (account.id == id) return &account;
  }
  return nullptr;
}

bool LocalAccountStore::load() {
  accounts_.clear();
  secrets_.clear();
  last_id_.clear();
  std::error_code ec;
  if (!fs::exists(file_, ec)) return !ec;
  bool ok = false;
  const std::string text = read_text(file_, &ok);
  if (!ok) return false;
  JsonValue root;
  if (!json_util::json_parse(text, root, nullptr) || !root.is_object()) return false;
  const JsonValue* schema = field(root, "schema");
  const JsonValue* rows = field(root, "accounts");
  if (!schema || !schema->is_int() || schema->as_int() != 1 || !rows || !rows->is_array()) {
    return false;
  }
  if (const JsonValue* last = field(root, "last")) {
    if (!last->is_string()) return false;
    last_id_ = last->as_string();
  }
  for (const JsonValue& item : *rows->as_array()) {
    if (!item.is_object()) return false;
    const JsonValue* id = field(item, "id");
    const JsonValue* name = field(item, "name");
    if (!id || !id->is_string() || !name || !name->is_string()) return false;
    LocalAccount account;
    account.id = id->as_string();
    account.name = name->as_string();
    if (!valid_account_key(account.id) || account.name.empty() || find(account.id)) return false;
    if (const JsonValue* access = field(item, "catalog_access")) {
      if (!access->is_bool()) return false;
      account.catalog_access = access->as_bool();
    }
    if (const JsonValue* adopt = field(item, "adopt_settings")) {
      if (!adopt->is_bool()) return false;
      account.adopt_settings = adopt->as_bool();
    }
    const JsonValue* salt = field(item, "salt");
    const JsonValue* hash = field(item, "password_hash");
    // Both fields are absent for a passwordless account. Damaged credential
    // records must never be treated as passwordless.
    if ((salt == nullptr) != (hash == nullptr)) return false;
    Secret secret;
    if (hash) {
      if (!salt->is_string() || !hash->is_string()) return false;
      secret.salt_hex = salt->as_string();
      secret.hash_hex = hash->as_string();
      std::string raw;
      if (secret.hash_hex.size() != 64 || !from_hex(secret.hash_hex, raw) ||
          secret.salt_hex.size() != kSaltBytes * 2 || !from_hex(secret.salt_hex, raw)) {
        return false;
      }
      wipe(raw);
    }
    account.has_password = hash != nullptr;
    accounts_.push_back(std::move(account));
    secrets_.push_back(std::move(secret));
  }
  return true;
}

bool LocalAccountStore::save() {
  if (broken_ || secrets_.size() != accounts_.size()) return false;
  JsonArray rows;
  for (std::size_t i = 0; i < accounts_.size(); ++i) {
    const LocalAccount& account = accounts_[i];
    JsonObject row;
    row["id"] = JsonValue(account.id);
    row["name"] = JsonValue(account.name);
    row["catalog_access"] = JsonValue(account.catalog_access);
    row["adopt_settings"] = JsonValue(account.adopt_settings);
    if (account.has_password) {
      row["salt"] = JsonValue(secrets_[i].salt_hex);
      row["password_hash"] = JsonValue(secrets_[i].hash_hex);
    }
    rows.emplace_back(std::move(row));
  }
  JsonObject root;
  root["schema"] = JsonValue(1);
  root["last"] = JsonValue(last_id_);
  root["accounts"] = JsonValue(std::move(rows));
  return write_private(file_, json_util::json_stringify(JsonValue(std::move(root)), true) + "\n");
}

AccountResult LocalAccountStore::create(const std::string& name, const std::string& password) {
  AccountResult result;
  if (broken_) return result;
  if (!valid_account_key(name) || name == SettingsStore::kLocalAccount || name == kNamedLocal) {
    result.status = AccountStatus::kBadName;
    return result;
  }
  const AccountLock lock(file_);
  if (!lock.acquired()) return result;
  LocalAccountStore current(data_root_);
  if (current.broken_) return result;
  if (current.find(name) != nullptr) {
    result.status = AccountStatus::kExists;
    return result;
  }
  const bool first = current.accounts_.empty();
  LocalAccount account;
  account.id = name;
  account.name = name;
  account.catalog_access = first;
  account.adopt_settings = first;
  account.has_password = !password.empty();
  Secret secret;
  if (account.has_password) {
    unsigned char salt[kSaltBytes];
    if (!random_bytes(salt, kSaltBytes)) return result;
    secret.salt_hex = to_hex(salt, kSaltBytes);
    std::string salt_raw(reinterpret_cast<char*>(salt), kSaltBytes);
    for (unsigned char& byte : salt) byte = 0;
    secret.hash_hex = password_hash(salt_raw, password);
    wipe(salt_raw);
  }
  // Commit the account only after migration. A failed layout copy must
  // leave the first sign-up available, including after a process restart.
  bool copied = false;
  if (first && !migrate_layout(data_root_, account.id, copied)) return result;
  current.accounts_.push_back(account);
  current.secrets_.push_back(std::move(secret));
  current.last_id_ = account.id;
  if (!current.save()) {
    if (copied) ::unlink(account_layout_path(data_root_, account.id).c_str());
    return result;
  }
  *this = std::move(current);
  result.status = AccountStatus::kOk;
  result.account = std::move(account);
  return result;
}

AccountResult LocalAccountStore::sign_in(const std::string& name, const std::string& password) {
  AccountResult result;
  if (broken_) return result;
  if (!valid_account_key(name)) {
    result.status = AccountStatus::kBadName;
    return result;
  }
  const AccountLock lock(file_);
  if (!lock.acquired()) return result;
  LocalAccountStore current(data_root_);
  if (current.broken_) return result;
  const LocalAccount* account = current.find(name);
  if (!account) {
    result.status = AccountStatus::kUnknown;
    return result;
  }
  if (account->has_password) {
    const Secret& secret = current.secrets_[account - current.accounts_.data()];
    std::string salt_raw;
    if (!from_hex(secret.salt_hex, salt_raw)) return result;
    const std::string got = password_hash(salt_raw, password);
    wipe(salt_raw);
    if (!hashes_match(got, secret.hash_hex)) {
      result.status = AccountStatus::kBadPassword;
      return result;
    }
  }
  if (current.last_id_ != account->id) {
    current.last_id_ = account->id;
    if (!current.save()) return result;
  }
  result.status = AccountStatus::kOk;
  result.account = *account;
  *this = std::move(current);
  return result;
}

bool LocalAccountStore::set_catalog_access(const std::string& id, bool enabled) {
  if (broken_) return false;
  const AccountLock lock(file_);
  if (!lock.acquired()) return false;
  LocalAccountStore current(data_root_);
  if (current.broken_) return false;
  for (LocalAccount& account : current.accounts_) {
    if (account.id != id) continue;
    account.catalog_access = enabled;
    if (!current.save()) return false;
    *this = std::move(current);
    return true;
  }
  return false;
}

bool bind_account_settings(SettingsStore& settings, const LocalAccount& account) {
  if (!valid_account_key(account.id)) return false;
  const std::string key = account.id == SettingsStore::kLocalAccount ? kNamedLocal : account.id;
  const fs::path path = settings.account_path(key);
  std::error_code ec;
  const bool exists = fs::exists(path, ec);
  if (ec || (exists && !fs::is_regular_file(path, ec))) return false;
  // set_account normally seeds new profiles from local.json. Only the first
  // local operator is entitled to those settings.
  if (!account.adopt_settings && !exists &&
      !write_private(path, "{\n  \"schema\": 1,\n  \"values\": {}\n}\n")) {
    return false;
  }
  if (!settings.set_account(key)) return false;

  // The unbound dashboard keeps window state, navigation and remembered
  // control logins on the device. Once signed in they follow the local user.
  // Server launch options and shared project configuration remain on disk
  // in the device layer, accessible before sign-in.
  std::vector<PreferenceDefinition> migrated;
  for (auto row : builtin_preferences()) {
    if (row.scope != PreferenceScope::kDevice ||
        !(row.key.rfind("window.", 0) == 0 || row.key.rfind("ui.", 0) == 0 ||
          row.key == "extract.last_browse_dir" || row.key == "auth.last_account" ||
          row.key == "auth.profiles")) {
      continue;
    }
    if (settings.scope_of(row.key) == PreferenceScope::kAccount) continue;
    const bool adopt = account.adopt_settings && settings.contains(row.key);
    const std::string old_value = adopt ? settings.value(row.key) : std::string{};
    if (adopt) migrated.push_back(row);
    row.scope = PreferenceScope::kAccount;
    settings.define(row);
    if (adopt && !settings.contains(row.key) && !settings.set_value(row.key, old_value)) return false;
  }
  if (migrated.empty()) return true;
  // Only retire the old device values after their replacements are durable.
  // This also prevents a later reset-to-default from restoring the old value.
  if (!settings.save()) return false;
  for (auto& row : migrated) {
    settings.define(row);
    settings.remove(row.key);
    row.scope = PreferenceScope::kAccount;
    settings.define(row);
  }
  return settings.save();
}

}  // namespace rp::dashboard
