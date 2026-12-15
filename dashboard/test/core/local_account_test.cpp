#include "core/local_account.hpp"
#include "core/nav_registry.hpp"
#include "core/settings_store.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace fs = std::filesystem;
using rp::dashboard::AccountStatus;
using rp::dashboard::CatalogKeyStatus;
using rp::dashboard::LocalAccountStore;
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
  return std::string(std::istreambuf_iterator<char>(in), {});
}

class TempRoot {
 public:
  TempRoot() {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    path_ = fs::temp_directory_path() / ("rp-dash-accounts-" + std::to_string(stamp));
    fs::create_directories(path_);
  }
  ~TempRoot() { fs::remove_all(path_); }
  const fs::path& path() const { return path_; }

 private:
  fs::path path_;
};

void test_sha256() {
  check(rp::dashboard::sha256_hex("abc") ==
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
        "sha256 of abc");
  check(rp::dashboard::sha256_hex("") ==
            "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
        "sha256 of empty");
}

void test_nav() {
  const auto items = rp::dashboard::default_screen_descriptors();
  int references = -1;
  int search = -1;
  int dataset = -1;
  int library = -1;
  int provenance = -1;
  int crawl = -1;
  for (int i = 0; i < static_cast<int>(items.size()); ++i) {
    const auto& item = items[static_cast<std::size_t>(i)];
    if (item.id == "private_catalog") references = i;
    if (item.id == "search") search = i;
    if (item.id == "dataset") dataset = i;
    if (item.id == "library") library = i;
    if (item.id == "provenance") provenance = i;
    if (item.id == "crawl") crawl = i;
  }
  check(references >= 0, "references entry exists");
  if (references < 0) return;
  const auto& tab = items[static_cast<std::size_t>(references)];
  check(tab.label == "References", "tab label is References");
  check(tab.group == "Dataset & Models", "references sits in Dataset & Models");
  check(tab.summary.find("receipt") == std::string::npos, "description no longer mentions receipts");
  check(tab.summary.find("Reference library") != std::string::npos, "description names the reference library");
  check(search >= 0 && dataset >= 0 && references > search && references < dataset,
        "references is next to search and dataset");
  check(crawl >= 0 && items[static_cast<std::size_t>(crawl)].group == "Dataset & Models",
        "crawl stays in Dataset & Models");
  check(library >= 0 && items[static_cast<std::size_t>(library)].label == "Library",
        "library keeps its name");
  check(provenance >= 0 &&
            items[static_cast<std::size_t>(provenance)].group == "Creation & Pipeline",
        "provenance stays in Creation & Pipeline");
}

void test_catalog_key(const fs::path& root) {
  const fs::path missing = root / "no-such.key";
  check(rp::dashboard::inspect_catalog_key(missing) == CatalogKeyStatus::kMissing, "missing key");
  const fs::path short_key = root / "short.key";
  {
    std::ofstream out(short_key, std::ios::binary);
    out << "too-short";
  }
  check(rp::dashboard::inspect_catalog_key(short_key) == CatalogKeyStatus::kInvalid, "short key");
  const fs::path ready = root / "catalog.key";
  {
    std::ofstream out(ready, std::ios::binary);
    out << std::string(32, '\xA5');
  }
  check(rp::dashboard::inspect_catalog_key(ready) == CatalogKeyStatus::kReady, "32-byte key");
  check(rp::dashboard::inspect_catalog_key(root) == CatalogKeyStatus::kMissing,
        "directory is not a key");
  const fs::path home = root / "RoguePlay-Data" / "provenance";
  fs::create_directories(home);
  fs::create_symlink(ready, home / "catalog.key");
  check(rp::dashboard::inspect_catalog_key(home / "catalog.key") == CatalogKeyStatus::kReady,
        "follow symlink to a regular key");
  ::setenv("HOME", root.c_str(), 1);
  ::unsetenv("RP_PROVENANCE_HOME");
  ::unsetenv("RP_CATALOG_SESSION_MODE");
  check(rp::dashboard::catalog_key_path() == home / "catalog.key", "ready home key precedes drive");
  ::setenv("RP_PROVENANCE_HOME", "  \t ", 1);
  check(rp::dashboard::catalog_key_path() == home / "catalog.key", "ignore blank home override");
  ::setenv("RP_PROVENANCE_HOME", "  relative/path\t ", 1);
  check(rp::dashboard::catalog_key_path() == fs::current_path() / "relative/path/catalog.key",
        "trim and absolutize a relative catalog home like the pilot");
  ::setenv("RP_PROVENANCE_HOME", root.c_str(), 1);
  check(rp::dashboard::catalog_key_path() == ready, "explicit home takes precedence");
  ::setenv("RP_CATALOG_SESSION_MODE", "personal", 1);
  ::setenv("RP_CATALOG_SESSION_KEY_FILE", short_key.c_str(), 1);
  ::unsetenv("RP_CATALOG_SESSION_TOKEN");
  ::setenv("RP_CATALOG_SESSION_ORIGIN", "http://127.0.0.1:29999", 1);
  check(rp::dashboard::catalog_key_path() == ready, "ignore incomplete pilot session");
  ::setenv("RP_CATALOG_SESSION_TOKEN", "test-token", 1);
  check(rp::dashboard::catalog_key_path() == short_key, "personal pilot may specify another key filename");
  ::setenv("RP_CATALOG_SESSION_MODE", "synthetic", 1);
  check(rp::dashboard::catalog_key_path() == ready, "synthetic pilot does not select a personal key");
  check(rp::dashboard::catalog_auto_unlocks(true, CatalogKeyStatus::kReady), "access on unlocks");
  check(!rp::dashboard::catalog_auto_unlocks(false, CatalogKeyStatus::kReady), "access off stays locked");
  check(!rp::dashboard::catalog_auto_unlocks(true, CatalogKeyStatus::kMissing), "missing key stays locked");
  check(!rp::dashboard::catalog_auto_unlocks(true, CatalogKeyStatus::kInvalid), "bad key stays locked");
}

void test_accounts(const fs::path& root) {
  const fs::path layout = root / "dashboard" / "layout.ini";
  fs::create_directories(layout.parent_path());
  {
    std::ofstream out(layout);
    out << "kept-marker=ada\n";
  }
  SettingsStore settings(SettingsStore::default_path(root));
  settings.load();
  settings.set_string("ui.theme", "obsidian");
  settings.set_string("ui.last_screen", "search");
  settings.set_bool("ui.sidebar_collapsed", true);
  settings.set_string("auth.last_account", "operator");
  settings.set_string("auth.profiles", "operator");
  settings.set_int("window.width", 1432);
  settings.set_int("server.port", 9123);
  check(settings.save(), "save existing settings before the first account");

  LocalAccountStore accounts(root);
  const auto ada = accounts.create("ada", "secret");
  check(ada.status == AccountStatus::kOk, "create first account");
  check(ada.account.catalog_access, "first account has catalog access");
  check(ada.account.adopt_settings, "first account adopts existing settings");
  check(rp::dashboard::bind_account_settings(settings, ada.account), "bind first account");
  check(settings.get_string("ui.theme") == "obsidian", "first account keeps the saved theme");
  check(settings.get_string("ui.last_screen") == "search" && settings.get_bool("ui.sidebar_collapsed"),
        "first account keeps navigation");
  check(settings.get_string("auth.last_account") == "operator" &&
            settings.get_string("auth.profiles") == "operator",
        "first account adopts saved control login names");
  check(settings.get_int("window.width") == 1432, "first account keeps window defaults");
  check(settings.get_int("server.port") == 9123, "shared server port stays put");
  const std::string ada_layout = slurp(rp::dashboard::account_layout_path(root, "ada"));
  check(ada_layout.find("kept-marker=ada") != std::string::npos, "layout migrated onto the first account");
  check(slurp(layout).find("kept-marker=ada") != std::string::npos, "original layout file is still there");

  const std::string record = slurp(root / "dashboard" / "local-accounts.json");
  check(record.find("secret") == std::string::npos, "password is not stored in the clear");
  check(record.find("password_hash") != std::string::npos, "password is stored as a hash");

  check(accounts.sign_in("ada", "secret").status == AccountStatus::kOk, "sign in with password");
  check(accounts.sign_in("ada", "nope").status == AccountStatus::kBadPassword, "wrong password");
  check(accounts.sign_in("ada", "").status == AccountStatus::kBadPassword, "blank password rejected");
  check(accounts.sign_in("nobody", "").status == AccountStatus::kUnknown, "unknown account");
  check(accounts.create("ada", "").status == AccountStatus::kExists, "duplicate account");
  check(accounts.create("bad name", "").status == AccountStatus::kBadName, "rejects a spaced name");
  check(accounts.create("local", "").status == AccountStatus::kBadName, "reserve the pre-login profile");
  check(rp::dashboard::account_layout_path(root, "../ada").empty(), "reject invalid layout id");

  settings.set_string("ui.theme", "parchment");
  check(settings.save(), "save ada's theme");

  const auto bea = accounts.create("bea", "");
  check(bea.status == AccountStatus::kOk, "create second account");
  check(!bea.account.catalog_access, "new account defaults catalog access off");
  check(!bea.account.has_password, "password can be omitted");
  check(rp::dashboard::bind_account_settings(settings, bea.account), "bind second account");
  check(settings.value("ui.theme") == "velvet", "second account does not see ada's theme");
  check(settings.value("ui.last_screen") == "overview" && !settings.get_bool("ui.sidebar_collapsed"),
        "second account starts with default navigation");
  check(!settings.contains("auth.profiles") && !settings.contains("auth.last_account"),
        "second account cannot automatically select the operator's server profile");
  check(!settings.contains("window.width"), "second account starts with default window geometry");
  check(settings.get_int("server.port") == 9123, "shared port still visible to bea");
  check(accounts.sign_in("bea", "").status == AccountStatus::kOk, "sign in without a password");
  check(!fs::exists(rp::dashboard::account_layout_path(root, "bea")),
        "second account does not inherit the migrated layout");

  settings.set_string("ui.theme", "obsidian");
  settings.set_string("ui.last_screen", "dataset");
  check(settings.save(), "save bea's theme");
  check(settings.set_account("ada"), "switch back to ada");
  check(settings.get_string("ui.theme") == "parchment", "ada's theme is unchanged by bea");
  check(settings.get_string("ui.last_screen") == "search", "ada's previous route persists");
  settings.reset_to_default("ui.last_screen");
  check(settings.set_account("bea"), "switch back to bea");
  check(settings.get_string("ui.theme") == "obsidian", "bea's theme is her own");
  check(settings.get_string("ui.last_screen") == "dataset", "bea's route is her own");

  check(accounts.set_catalog_access("bea", true), "turn catalog access on");
  LocalAccountStore reloaded(root);
  const auto* again = reloaded.find("bea");
  check(again != nullptr && again->catalog_access, "catalog access flag persists");
  check(reloaded.sign_in("ada", "secret").status == AccountStatus::kOk, "password still verifies after reload");
  check(reloaded.find("ada") != nullptr && reloaded.find("ada")->catalog_access,
        "first account still has catalog access");
  SettingsStore reopened(SettingsStore::default_path(root));
  reopened.load();
  check(!reopened.contains("auth.last_account"), "no saved control account before login");
  check(rp::dashboard::bind_account_settings(reopened, ada.account), "bind a returning operator");
  check(reopened.value("ui.last_screen") == "overview", "migration does not undo a preference reset");
  check(reopened.get_string("auth.last_account") == "operator", "control login names survive restart");
}

void test_failed_migration(const fs::path& root) {
  const fs::path dir = root / "dashboard";
  fs::create_directories(dir);
  std::ofstream(dir / "layout.ini") << "keep=1\n";
  std::ofstream(dir / "accounts") << "blocks directory creation";
  LocalAccountStore store(root);
  check(store.create("first", "").status == AccountStatus::kIo, "layout copy failure reported");
  check(store.accounts().empty() && LocalAccountStore(root).accounts().empty(),
        "failed migration never publishes an account");
  fs::remove(dir / "accounts");
  const auto retry = store.create("first", "");
  check(retry.status == AccountStatus::kOk && retry.account.adopt_settings &&
            slurp(rp::dashboard::account_layout_path(root, "first")) == "keep=1\n",
        "operator can retry after fixing the layout directory");
}

void test_multiple_windows(const fs::path& root) {
  LocalAccountStore first(root);
  LocalAccountStore second(root);
  check(first.create("one", "").status == AccountStatus::kOk, "first dashboard creates operator");
  const auto other = second.create("two", "");
  check(other.status == AccountStatus::kOk && !other.account.catalog_access && !other.account.adopt_settings,
        "a stale second dashboard cannot create another operator");
  check(second.set_catalog_access("two", true), "update another window's account");
  check(first.sign_in("one", "").status == AccountStatus::kOk, "sign in from stale window");
  const LocalAccountStore latest(root);
  check(latest.find("two") && latest.find("two")->catalog_access,
        "remembering a login preserves other accounts and access changes");
  const auto file = root / "dashboard/local-accounts.json";
  std::ofstream(file) << R"({"schema":1,"accounts":[{"id":"one","name":"one","salt":false,"password_hash":false}]})";
  check(!first.set_catalog_access("one", false) && first.find("one") && first.find("one")->catalog_access,
        "an access update that cannot be persisted does not take effect");
  LocalAccountStore damaged(root);
  check(damaged.broken() && damaged.sign_in("one", "").status == AccountStatus::kIo,
        "malformed credential fields cannot enable passwordless login");
}

void test_legacy_local_name(const fs::path& root) {
  fs::create_directories(root / "dashboard");
  std::ofstream(root / "dashboard/local-accounts.json")
      << R"({"schema":1,"accounts":[{"id":"operator","name":"operator","adopt_settings":true},)"
         R"({"id":"local","name":"local","adopt_settings":false}]})";
  LocalAccountStore store(root);
  const auto login = store.sign_in("local", "");
  SettingsStore settings(SettingsStore::default_path(root));
  settings.load();
  settings.set_string("ui.theme", "obsidian");
  check(login.status == AccountStatus::kOk && rp::dashboard::bind_account_settings(settings, login.account),
        "legacy account named local can still log in");
  check(settings.account() != SettingsStore::kLocalAccount && settings.value("ui.theme") == "velvet",
        "legacy collaborator named local cannot inherit operator preferences");
}

}  // namespace

int main() {
  test_sha256();
  test_nav();
  TempRoot root;
  test_catalog_key(root.path());
  test_accounts(root.path());
  test_failed_migration(root.path() / "migration");
  test_multiple_windows(root.path() / "windows");
  test_legacy_local_name(root.path() / "legacy");
  if (g_failures != 0) {
    std::cerr << g_failures << " failure(s)\n";
    return 1;
  }
  std::cout << "local_account_tests ok\n";
  return 0;
}
