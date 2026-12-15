#include "core/settings_store.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>

namespace rp::dashboard {

namespace fs = std::filesystem;
using json_util::JsonObject;
using json_util::JsonValue;

namespace {

constexpr const char* kDeviceFile = "device.json";
constexpr const char* kPreferencesDir = "preferences";
constexpr const char* kLegacyFile = "native_settings.json";
constexpr const char* kLayoutFile = "layout.ini";
// A member of device.json: a source of the migration could not be read, so load() tries again.
// true: nothing was copied yet. "account": only local.json's half is still to do.
constexpr const char* kPendingMember = "legacy_pending";
// Preference files are shallow. The parser, the printer and the destructor all recurse, and
// pretty printing grows with the square of the depth, so deeper input counts as corrupt.
constexpr int kMaxDepth = 32;

// ---- Files -----------------------------------------------------------------------------------

enum class ReadStatus { kAbsent, kOk, kCorrupt, kUnreadable };

ReadStatus read_file(const fs::path& file, std::string& out) {
  const int fd = ::open(file.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) return errno == ENOENT ? ReadStatus::kAbsent : ReadStatus::kUnreadable;
  out.clear();
  char buffer[8192];
  while (true) {
    const ssize_t n = ::read(fd, buffer, sizeof(buffer));
    if (n == 0) break;
    if (n < 0) {
      if (errno == EINTR) continue;
      ::close(fd);
      return ReadStatus::kUnreadable;
    }
    out.append(buffer, static_cast<size_t>(n));
  }
  ::close(fd);
  return ReadStatus::kOk;
}

bool ensure_dir(const fs::path& dir, bool make_private) {
  if (dir.empty()) return true;
  std::error_code ec;
  fs::create_directories(dir, ec);
  if (ec) return false;
  if (make_private) ::chmod(dir.c_str(), 0700);
  return true;
}

bool write_all(int fd, const std::string& payload) {
  const char* ptr = payload.data();
  size_t remaining = payload.size();
  while (remaining > 0) {
    const ssize_t n = ::write(fd, ptr, remaining);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return false;
    ptr += n;
    remaining -= static_cast<size_t>(n);
  }
  return ::fsync(fd) == 0;
}

// Writes a sibling .tmp file with mode 0600, then renames it over `file`.
bool write_atomic(const fs::path& file, const std::string& payload) {
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  const fs::path tmp =
      file.string() + "." + std::to_string(::getpid()) + "." + std::to_string(stamp) + ".tmp";
  const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
  if (fd < 0) return false;
  ::fchmod(fd, 0600);
  const bool written = write_all(fd, payload);
  ::close(fd);
  if (!written || ::rename(tmp.c_str(), file.c_str()) != 0) {
    ::unlink(tmp.c_str());
    return false;
  }
  const fs::path parent = file.has_parent_path() ? file.parent_path() : fs::path(".");
  const int dir = ::open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (dir >= 0) {
    ::fsync(dir);
    ::close(dir);
  }
  return true;
}

bool has_backup(const fs::path& dir, const std::string& name, const std::string& content) {
  std::error_code ec;
  for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
    std::string existing;
    if (it->path().filename().string().rfind(name + ".", 0) == 0 &&
        read_file(it->path(), existing) == ReadStatus::kOk && existing == content) {
      return true;
    }
  }
  return false;
}

// Copies `content` to a new, timestamped file in `dir`; never overwrites an earlier backup, and
// writes none when an earlier one already holds the same content.
bool write_backup(const fs::path& dir, const std::string& name, const std::string& content) {
  if (!ensure_dir(dir, true)) return false;
  if (has_backup(dir, name, content)) return true;
  const std::time_t now = std::time(nullptr);
  std::tm utc{};
  ::gmtime_r(&now, &utc);
  char stamp[32];
  std::strftime(stamp, sizeof(stamp), "%Y%m%dT%H%M%SZ", &utc);
  const std::string base = (dir / (name + "." + stamp)).string();
  for (int n = 0; n < 1000; ++n) {
    const std::string target = n == 0 ? base : base + "-" + std::to_string(n);
    const int fd = ::open(target.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0) {
      if (errno == EEXIST) continue;
      return false;
    }
    ::fchmod(fd, 0600);
    const bool written = write_all(fd, content);
    ::close(fd);
    if (!written) ::unlink(target.c_str());
    return written;
  }
  return false;
}

// An exclusive lock shared by every instance that uses the same files. Never nest two.
class FileLock {
 public:
  explicit FileLock(const fs::path& file) {
    fd_ = ::open(file.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd_ < 0) return;
    while (::flock(fd_, LOCK_EX) != 0) {
      if (errno != EINTR) break;
    }
  }
  ~FileLock() {
    if (fd_ >= 0) ::close(fd_);
  }
  FileLock(const FileLock&) = delete;
  FileLock& operator=(const FileLock&) = delete;

 private:
  int fd_ = -1;
};

// ---- The file format -------------------------------------------------------------------------

struct Document {
  int schema = SettingsStore::kSchemaVersion;
  JsonObject members;  // the whole top object, so members added later survive a rewrite
  JsonObject values;
};

// json_parse for input no deeper than kMaxDepth.
bool parse_shallow(const std::string& text, JsonValue& out) {
  int depth = 0;
  bool in_string = false;
  for (size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];
    if (in_string) {
      if (c == '\\') {
        ++i;
      } else if (c == '"') {
        in_string = false;
      }
    } else if (c == '"') {
      in_string = true;
    } else if (c == '[' || c == '{') {
      if (++depth > kMaxDepth) return false;
    } else if (c == ']' || c == '}') {
      --depth;
    }
  }
  return json_util::json_parse(text, out);
}

bool parse_document(const std::string& text, Document& out) {
  JsonValue root;
  if (!parse_shallow(text, root) || !root.is_object()) return false;
  const JsonValue* schema = root.find("schema");
  const JsonValue* values = root.find("values");
  if (!schema || !schema->is_int() || schema->as_int() < 1 || !values || !values->is_object()) {
    return false;
  }
  out.schema = static_cast<int>(schema->as_int());
  out.members = *root.as_object();
  out.values = *values->as_object();
  return true;
}

ReadStatus read_document(const fs::path& file, Document& out, std::string* raw = nullptr) {
  std::string text;
  const ReadStatus status = read_file(file, text);
  if (status != ReadStatus::kOk) return status;
  if (raw) *raw = text;
  return parse_document(text, out) ? ReadStatus::kOk : ReadStatus::kCorrupt;
}

bool write_document(const fs::path& file, const Document& document) {
  JsonObject top = document.members;
  top["schema"] = JsonValue(std::max(document.schema, SettingsStore::kSchemaVersion));
  top["values"] = JsonValue(document.values);
  return write_atomic(file, json_util::json_stringify(JsonValue(std::move(top)), true) + "\n");
}

std::optional<std::string> text_of(const JsonValue& value) {
  if (value.is_string()) return value.as_string();
  if (value.is_bool()) return std::string(value.as_bool() ? "true" : "false");
  if (value.is_number()) return json_util::json_stringify(value);
  return std::nullopt;
}

// The old flat file: one object of values. False when it is not that.
bool parse_legacy(const std::string& text, JsonObject& out) {
  JsonValue root;
  if (!parse_shallow(text, root) || !root.is_object()) return false;
  out = *root.as_object();
  return true;
}

// Copies each legacy value to the map of its scope; a value already there wins.
void split_legacy(const std::vector<PreferenceDefinition>& catalog, const JsonObject& legacy,
                  JsonObject& device, JsonObject& account) {
  for (const auto& [key, value] : legacy) {
    const auto row = std::find_if(catalog.begin(), catalog.end(),
                                  [&key = key](const auto& d) { return d.key == key; });
    const bool is_account = row != catalog.end() && row->scope == PreferenceScope::kAccount;
    (is_account ? account : device).emplace(key, value);
  }
}

}  // namespace

// ---- Construction and paths ------------------------------------------------------------------

SettingsStore::SettingsStore(fs::path device_file)
    : path_(std::move(device_file)), catalog_(builtin_preferences()) {
  accounts_dir_ = path_.parent_path() / (path_.filename() == kDeviceFile
                                             ? std::string("accounts")
                                             : path_.stem().string() + ".accounts");
}

fs::path SettingsStore::default_path(const fs::path& data_root) {
  return data_root / "dashboard" / kPreferencesDir / kDeviceFile;
}

fs::path SettingsStore::account_path(const std::string& key) const {
  return valid_account_key(key) ? accounts_dir_ / (key + ".json") : fs::path();
}

fs::path SettingsStore::backup_dir() const { return path_.parent_path() / "backup"; }

bool SettingsStore::standard_layout() const {
  return path_.filename() == kDeviceFile && path_.parent_path().filename() == kPreferencesDir;
}

// ---- Load, migrate, save ---------------------------------------------------------------------

bool SettingsStore::migration_due() const {
  if (!standard_layout()) return false;
  std::error_code ec;
  if (fs::exists(path_, ec) || ec) return false;
  return fs::exists(path_.parent_path().parent_path() / kLegacyFile, ec);
}

// A source that cannot be read must not block saving for good: device.json is written without
// it and marked, the originals stay, and `retry_pending` picks the values up once they can be
// read. Values already in the new files win over the old ones, here and after an interruption
// (the other way round, a lost device.json would let the old file undo newer account edits).
bool SettingsStore::migrate(bool retry_pending) const {
  const bool first = migration_due();
  Document device;
  if (!first) {
    if (!retry_pending || !standard_layout() ||
        read_document(path_, device) != ReadStatus::kOk || !device.members.count(kPendingMember)) {
      return true;
    }
  }
  const fs::path dashboard = path_.parent_path().parent_path();

  std::string legacy_text;
  const ReadStatus source = read_file(dashboard / kLegacyFile, legacy_text);
  if (source == ReadStatus::kUnreadable) {
    if (!first) return true;
    device.members[kPendingMember] = JsonValue(true);
    return write_document(path_, device);
  }
  // Backups first; without them nothing new is written and the next start tries again. After
  // device.json exists a failure here never blocks a save.
  if (source == ReadStatus::kOk &&
      !write_backup(backup_dir(), std::string(kLegacyFile) + ".pre-migration", legacy_text)) {
    return !first;
  }
  // Nothing is moved out of layout.ini and it stays where it is, so its copy is best effort.
  std::string layout_text;
  if (read_file(dashboard / kLayoutFile, layout_text) == ReadStatus::kOk) {
    write_backup(backup_dir(), std::string(kLayoutFile) + ".pre-migration", layout_text);
  }

  JsonObject legacy;
  parse_legacy(legacy_text, legacy);  // a corrupt file is backed up above; defaults are used

  const fs::path local_file = account_path(kLocalAccount);
  Document local;
  std::string local_raw;
  const ReadStatus local_status = read_document(local_file, local, &local_raw);
  if (local_status == ReadStatus::kCorrupt) {
    if (!write_backup(backup_dir(), "account-local.json.corrupt", local_raw)) return !first;
    local = Document{};
  }

  // Device values are copied once: copying again would undo a reset made since.
  const auto pending = device.members.find(kPendingMember);
  JsonObject copied_before;
  const bool account_only = pending != device.members.end() && pending->second.is_string();
  split_legacy(catalog_, legacy, account_only ? copied_before : device.values, local.values);
  if (local_status == ReadStatus::kUnreadable) {
    device.members[kPendingMember] = JsonValue("account");  // the account values wait
  } else {
    if (!local.values.empty() &&
        (!ensure_dir(accounts_dir_, true) || !write_document(local_file, local))) {
      return !first;
    }
    device.members.erase(kPendingMember);
  }
  // Last: its presence says the migration ran.
  return write_document(path_, device) || !first;
}

std::string SettingsStore::corrupt_name(const fs::path& file) const {
  const std::string prefix = file.parent_path() == accounts_dir_ ? "account-" : "";
  return prefix + file.filename().string() + ".corrupt";
}

// Reads one file into `layer`. A corrupt file is backed up and replaced with an empty one.
bool SettingsStore::read_layer(Layer& layer, const fs::path& file) const {
  layer = Layer{};
  Document document;
  std::string raw;
  const ReadStatus status = read_document(file, document, &raw);
  if (status == ReadStatus::kOk) {
    layer.values = std::move(document.values);
    return true;
  }
  if (status == ReadStatus::kCorrupt) {
    if (write_backup(backup_dir(), corrupt_name(file), raw)) {
      write_document(file, Document{});
    }
  }
  return false;
}

bool SettingsStore::load() {
  ensure_dir(path_.parent_path(), standard_layout());
  const FileLock lock(path_.string() + ".lock");
  if (!migrate(true)) {
    // The migration could not complete (see save()). Show the old values meanwhile.
    device_ = Layer{};
    account_ = Layer{};
    std::string text;
    JsonObject legacy;
    if (read_file(path_.parent_path().parent_path() / kLegacyFile, text) != ReadStatus::kOk ||
        !parse_legacy(text, legacy)) {
      return false;
    }
    split_legacy(catalog_, legacy, device_.values, account_.values);
    return true;
  }
  const bool loaded = read_layer(device_, path_);
  read_layer(account_, account_path(account_key_));
  return loaded;
}

bool SettingsStore::save_layer(Layer& layer, const fs::path& file, bool create_empty) const {
  Document document;
  std::string raw;
  const ReadStatus status = read_document(file, document, &raw);
  // Never overwrite what we cannot read; with nothing to write that is no failure.
  if (status == ReadStatus::kUnreadable) return layer.dirty.empty();
  if (status == ReadStatus::kOk) {
    if (layer.dirty.empty()) return true;
    for (const auto& key : layer.dirty) {
      const auto it = layer.values.find(key);
      if (it == layer.values.end()) {
        document.values.erase(key);
      } else {
        document.values[key] = it->second;
      }
    }
  } else {
    if (status == ReadStatus::kAbsent && layer.values.empty() && !create_empty) {
      layer.dirty.clear();
      return true;
    }
    if (status == ReadStatus::kCorrupt &&
        !write_backup(backup_dir(), corrupt_name(file), raw)) {
      return false;
    }
    // Nothing on disk to merge with: everything this instance holds.
    document = Document{};
    document.values = layer.values;
  }
  if (!ensure_dir(file.parent_path(), file.parent_path() == accounts_dir_ || standard_layout()) ||
      !write_document(file, document)) {
    return false;
  }
  layer.dirty.clear();
  return true;
}

// The merged file is not read back into memory: what this instance holds is what its window
// shows, and load() / reload() pick up the other instance's changes and announce them.
bool SettingsStore::save() const {
  if (!ensure_dir(path_.parent_path(), standard_layout())) return false;
  const FileLock lock(path_.string() + ".lock");
  if (!migrate(false)) return false;
  const bool account_ok = save_layer(account_, account_path(account_key_), false);
  const bool device_ok = save_layer(device_, path_, true);
  return account_ok && device_ok;
}

// ---- Catalog and values ----------------------------------------------------------------------

void SettingsStore::define(PreferenceDefinition definition) {
  for (auto& row : catalog_) {
    if (row.key == definition.key) {
      row = std::move(definition);
      return;
    }
  }
  catalog_.push_back(std::move(definition));
}

const PreferenceDefinition* SettingsStore::definition(const std::string& key) const {
  for (const auto& row : catalog_) {
    if (row.key == key) return &row;
  }
  return nullptr;
}

PreferenceScope SettingsStore::scope_of(const std::string& key) const {
  // Never depends on the current account: what an account file holds under a key this build
  // has no row for is written back as it was, and not read.
  const auto* row = definition(key);
  return row ? row->scope : PreferenceScope::kDevice;
}

SettingsStore::Layer& SettingsStore::layer_for(const std::string& key) {
  switch (scope_of(key)) {
    case PreferenceScope::kAccount: return account_;
    case PreferenceScope::kSession: return session_;
    case PreferenceScope::kDevice: break;
  }
  return device_;
}

const JsonValue* SettingsStore::find(const std::string& key) const {
  const Layer& layer = const_cast<SettingsStore*>(this)->layer_for(key);
  const auto it = layer.values.find(key);
  return it == layer.values.end() ? nullptr : &it->second;
}

std::optional<std::string> SettingsStore::valid_text(const std::string& key) const {
  const JsonValue* stored = find(key);
  if (!stored) return std::nullopt;
  auto text = text_of(*stored);
  const auto* row = definition(key);
  if (!text || !row) return text;
  return accept_preference(*row, *text);
}

std::string SettingsStore::value(const std::string& key) const {
  if (auto text = valid_text(key)) return *text;
  const auto* row = definition(key);
  return row ? row->default_value : std::string();
}

std::string SettingsStore::get_string(const std::string& key, std::string_view fallback) const {
  const auto text = valid_text(key);
  return text ? *text : std::string(fallback);
}

int SettingsStore::get_int(const std::string& key, int fallback) const {
  const auto text = valid_text(key);
  if (!text) return fallback;
  const auto number = coerce_preference(PreferenceType::kInt, *text);
  return number ? std::stoi(*number) : fallback;
}

bool SettingsStore::get_bool(const std::string& key, bool fallback) const {
  const auto text = valid_text(key);
  if (!text) return fallback;
  const auto flag = coerce_preference(PreferenceType::kBool, *text);
  return flag ? *flag == "true" : fallback;
}

bool SettingsStore::set_value(const std::string& key, std::string_view raw) {
  std::string text(raw);
  if (const auto* row = definition(key)) {
    const auto accepted = accept_preference(*row, raw);
    if (!accepted) return false;
    text = *accepted;
  }
  if (valid_text(key) == text) return true;  // unchanged: not a change to save
  const std::string before = value(key);
  Layer& layer = layer_for(key);
  layer.values[key] = JsonValue(text);
  layer.dirty.insert(key);
  if (value(key) != before) notify(key);
  return true;
}

void SettingsStore::set_string(const std::string& key, std::string value) {
  set_value(key, value);
}

void SettingsStore::set_int(const std::string& key, int value) {
  set_value(key, std::to_string(value));
}

void SettingsStore::set_bool(const std::string& key, bool value) {
  set_value(key, value ? "true" : "false");
}

void SettingsStore::remove(const std::string& key) {
  const std::string before = value(key);
  Layer& layer = layer_for(key);
  layer.values.erase(key);
  layer.dirty.insert(key);
  if (value(key) != before) notify(key);
}

bool SettingsStore::contains(const std::string& key) const { return find(key) != nullptr; }

size_t SettingsStore::size() const {
  return device_.values.size() + account_.values.size() + session_.values.size();
}

// ---- Accounts and subscribers ----------------------------------------------------------------

bool SettingsStore::set_account(const std::string& key) {
  if (!valid_account_key(key)) return false;
  if (key == account_key_) return true;
  if (!ensure_dir(path_.parent_path(), standard_layout())) return false;
  const auto before = snapshot();
  {
    const FileLock lock(path_.string() + ".lock");
    if (!migrate(false)) return false;
    const fs::path current = account_path(account_key_);
    if (!save_layer(account_, current, false)) {
      // An unreadable file can never take these changes, and staying would hand this
      // account's values to the next person. Any other failure may pass, so stay.
      std::string ignored;
      if (read_file(current, ignored) != ReadStatus::kUnreadable) return false;
    }
    save_layer(device_, path_, true);  // if it fails the changes stay held here
    const fs::path target = account_path(key);
    std::error_code ec;
    if (key != kLocalAccount && !fs::exists(target, ec)) {
      Document local;
      if (read_document(account_path(kLocalAccount), local) == ReadStatus::kOk &&
          (!ensure_dir(accounts_dir_, true) || !write_document(target, local))) {
        return false;
      }
    }
    account_key_ = key;
    read_layer(account_, target);
  }
  notify_changes(before);
  const auto listeners = account_subscribers_;  // a callback may unsubscribe
  for (const auto& listener : listeners) listener.second(account_key_);
  return true;
}

bool SettingsStore::reload() {
  const auto before = snapshot();
  const bool loaded = load();
  notify_changes(before);
  return loaded;
}

int SettingsStore::subscribe(ChangeCallback callback) {
  subscribers_.emplace_back(next_subscriber_, std::move(callback));
  return next_subscriber_++;
}

int SettingsStore::subscribe_account(AccountCallback callback) {
  account_subscribers_.emplace_back(next_subscriber_, std::move(callback));
  return next_subscriber_++;
}

void SettingsStore::unsubscribe(int id) {
  const auto matches = [id](const auto& s) { return s.first == id; };
  subscribers_.erase(std::remove_if(subscribers_.begin(), subscribers_.end(), matches),
                     subscribers_.end());
  account_subscribers_.erase(
      std::remove_if(account_subscribers_.begin(), account_subscribers_.end(), matches),
      account_subscribers_.end());
}

std::map<std::string, std::string> SettingsStore::snapshot() const {
  std::map<std::string, std::string> out;
  for (const auto& row : catalog_) out[row.key] = value(row.key);
  for (const Layer* layer : std::initializer_list<const Layer*>{&device_, &account_, &session_}) {
    for (const auto& entry : layer->values) out[entry.first] = value(entry.first);
  }
  return out;
}

void SettingsStore::notify_changes(const std::map<std::string, std::string>& before) const {
  auto after = snapshot();
  for (const auto& entry : before) after.emplace(entry.first, value(entry.first));
  for (const auto& [key, now] : after) {
    const auto was = before.find(key);
    if (was == before.end() ? !now.empty() : was->second != now) notify(key);
  }
}

void SettingsStore::notify(const std::string& key) const {
  const auto subscribers = subscribers_;  // a callback may unsubscribe
  for (const auto& subscriber : subscribers) subscriber.second(key, value(key));
}

}  // namespace rp::dashboard
