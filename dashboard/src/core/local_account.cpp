#include "core/local_account.hpp"

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <utility>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include "core/json/json_util.hpp"
#include "core/preference_catalog.hpp"
#include "core/settings_store.hpp"

namespace rp::dashboard {
namespace {

namespace fs = std::filesystem;
using json_util::JsonArray;
using json_util::JsonObject;
using json_util::JsonValue;

constexpr std::size_t kKeyBytes = 32;
constexpr std::size_t kSaltBytes = 16;
// "local" belongs to the pre-login SettingsStore. Keep any existing user
// named "local" in a separate account file without changing their login id.
constexpr const char* kNamedLocal = "__dashboard_local__";

void wipe(std::string& text) {
  volatile char* bytes = text.data();
  for (std::size_t i = 0; i < text.size(); ++i) bytes[i] = 0;
  text.clear();
}

uint32_t rotr(uint32_t value, uint32_t bits) {
  return (value >> bits) | (value << (32 - bits));
}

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

std::string sha256_hex(std::string_view data) {
  static constexpr uint32_t k[64] = {
      0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u,
      0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu,
      0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu,
      0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau, 0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
      0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu,
      0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu,
      0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u, 0x19a4c116u,
      0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
      0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u,
      0xc67178f2u};
  uint32_t h0 = 0x6a09e667u, h1 = 0xbb67ae85u, h2 = 0x3c6ef372u, h3 = 0xa54ff53au;
  uint32_t h4 = 0x510e527fu, h5 = 0x9b05688cu, h6 = 0x1f83d9abu, h7 = 0x5be0cd19u;

  const uint64_t bit_len = static_cast<uint64_t>(data.size()) * 8ull;
  std::string padded(data);
  padded.push_back(static_cast<char>(0x80));
  while ((padded.size() % 64) != 56) padded.push_back('\0');
  for (int shift = 56; shift >= 0; shift -= 8) {
    padded.push_back(static_cast<char>((bit_len >> shift) & 0xffu));
  }

  for (std::size_t offset = 0; offset < padded.size(); offset += 64) {
    const auto* block = reinterpret_cast<const unsigned char*>(padded.data() + offset);
    uint32_t w[64];
    for (int i = 0; i < 16; ++i) {
      const unsigned char* p = block + i * 4;
      w[i] = (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
    }
    for (int i = 16; i < 64; ++i) {
      const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
      const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
      w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = h0, b = h1, c = h2, d = h3, e = h4, f = h5, g = h6, h = h7;
    for (int i = 0; i < 64; ++i) {
      const uint32_t s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
      const uint32_t ch = (e & f) ^ ((~e) & g);
      const uint32_t temp1 = h + s1 + ch + k[i] + w[i];
      const uint32_t s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
      const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
      const uint32_t temp2 = s0 + maj;
      h = g;
      g = f;
      f = e;
      e = d + temp1;
      d = c;
      c = b;
      b = a;
      a = temp1 + temp2;
    }
    h0 += a;
    h1 += b;
    h2 += c;
    h3 += d;
    h4 += e;
    h5 += f;
    h6 += g;
    h7 += h;
  }
  wipe(padded);

  const uint32_t words[8] = {h0, h1, h2, h3, h4, h5, h6, h7};
  std::ostringstream out;
  out << std::hex << std::setfill('0');
  for (uint32_t word : words) out << std::setw(8) << word;
  return out.str();
}

CatalogKeyStatus inspect_catalog_key(const fs::path& path) {
  if (path.empty()) return CatalogKeyStatus::kMissing;
  std::error_code ec;
  // status follows a symlink. A link to the key file is the key file.
  const auto kind = fs::status(path, ec);
  if (ec || !fs::is_regular_file(kind)) return CatalogKeyStatus::kMissing;
  const auto size = fs::file_size(path, ec);
  if (ec) return CatalogKeyStatus::kMissing;
  return size == kKeyBytes ? CatalogKeyStatus::kReady : CatalogKeyStatus::kInvalid;
}

namespace {

const char* nonempty_env(const char* key) {
  const char* value = std::getenv(key);
  return value && *value ? value : nullptr;
}

bool key_ready(const fs::path& home) {
  if (home.empty()) return false;
  return inspect_catalog_key(home / "catalog.key") == CatalogKeyStatus::kReady;
}

}  // namespace

fs::path catalog_key_path() {
  const char* mode = nonempty_env("RP_CATALOG_SESSION_MODE");
  if (mode && std::string_view(mode) == "personal" && nonempty_env("RP_CATALOG_SESSION_TOKEN") &&
      nonempty_env("RP_CATALOG_SESSION_ORIGIN")) {
    if (const char* key = nonempty_env("RP_CATALOG_SESSION_KEY_FILE")) return fs::path(key);
  }
  if (const char* env = nonempty_env("RP_PROVENANCE_HOME")) {
    constexpr std::string_view whitespace = " \t\r\n\v\f";
    const std::string_view raw(env);
    const auto first = raw.find_first_not_of(whitespace);
    if (first != std::string_view::npos) {
      const auto last = raw.find_last_not_of(whitespace);
      std::error_code ec;
      const auto dir = fs::absolute(fs::path(raw.substr(first, last - first + 1)), ec);
      return ec ? fs::path{} : dir / "catalog.key";
    }
  }
  const char* home = nonempty_env("HOME");
  const fs::path local = home ? fs::path(home) / "RoguePlay-Data" / "provenance" : fs::path{};
  if (key_ready(local)) return local / "catalog.key";
  // The just recipes use the same fallback when the variable is unset and the
  // home copy is not a ready key. This is the machine catalog Cross uses.
  const fs::path drive{"/run/media/pkhunter/3d451180-2fa3-4340-a650-d16d05c4b491/"
                       "Rogue-Play-Datasets/Provenance"};
  if (key_ready(drive)) return drive / "catalog.key";
  if (!local.empty()) return local / "catalog.key";
  return {};
}

bool catalog_auto_unlocks(bool catalog_access, CatalogKeyStatus key) {
  return catalog_access && key == CatalogKeyStatus::kReady;
}

fs::path account_layout_path(const fs::path& data_root, const std::string& account_id) {
  if (!valid_account_key(account_id)) return {};
  return data_root / "dashboard" / "accounts" / account_id / "layout.ini";
}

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
