// net/token_store with the session bus unreachable: the token is served from memory, the
// store says why it will not be kept, and no file anywhere under a temporary home holds it.
// QtKeychain can fall back to a plaintext settings file. That path belongs to its KWallet
// backend, which it only picks when a session bus answers, so with no bus this test shows
// that nothing is written here, not that setInsecureFallback(false) is what prevents it.

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>

#include <cstdlib>
#include <iostream>

#include "net/token_store.hpp"

namespace {

int failures = 0;

void check(bool ok, const char* what) {
  if (!ok) {
    ++failures;
    std::cerr << "FAIL: " << what << "\n";
  }
}

// Files under `root` holding the secret, in any of the encodings a settings file might use.
int files_holding(const QString& root, const QByteArray& secret) {
  const QByteArray utf16(reinterpret_cast<const char*>(QString::fromLatin1(secret).utf16()), secret.size() * 2);
  int found = 0;
  QDirIterator it(root, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
  while (it.hasNext()) {
    QFile file(it.next());
    if (!file.open(QIODevice::ReadOnly)) continue;
    const QByteArray data = file.readAll();
    if (data.contains(secret) || data.contains(secret.toBase64()) || data.contains(utf16)) ++found;
  }
  return found;
}

}  // namespace

int main(int argc, char** argv) {
  // Set before Qt or GLib read any of it, so nothing can reach the real keyring or home.
  QTemporaryDir home;
  if (!home.isValid()) return EXIT_FAILURE;
  const QByteArray base = home.path().toLocal8Bit();
  for (const auto& [name, sub] : {std::pair<const char*, const char*>{"HOME", "/home"},
                                  {"XDG_CONFIG_HOME", "/config"},
                                  {"XDG_DATA_HOME", "/data"},
                                  {"XDG_CACHE_HOME", "/cache"},
                                  {"XDG_RUNTIME_DIR", "/runtime"}}) {
    QDir().mkpath(home.path() + QLatin1String(sub));
    qputenv(name, base + sub);
  }
  QFile::setPermissions(home.path() + "/runtime", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
  qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nonexistent");

  QCoreApplication app(argc, argv);
  app.setApplicationName("ca-dashboard-token-store-test");
  app.setOrganizationName("CodingAssistants");

  const QByteArray secret = "AA-TEST-EVENT-not-a-real-token-8f31c2";
  const QString key = "lead@loopback|" + home.path();

  // Turned off: memory only.
  qputenv(rp::dashboard::kKeyringEnv, "off");
  auto off = rp::dashboard::make_token_store();
  off->write(key, secret);
  check(off->read(key) == secret, "memory store keeps the token for the run");
  check(!off->persistent() && !off->unavailable_reason().isEmpty(), "memory store says why");
  off->remove(key);
  check(off->read(key).isEmpty(), "removed");

  // The real keyring code, with no bus to reach.
  qunsetenv(rp::dashboard::kKeyringEnv);
  auto store = rp::dashboard::make_token_store();
  if (store->unavailable_reason().contains("no system keyring support")) {
    std::cout << "SKIP: built without QtKeychain\n";
    return 77;
  }
  check(store->read(key).isEmpty(), "nothing saved yet");
  store->write(key, secret);
  check(!store->persistent() && !store->unavailable_reason().isEmpty(), "a failed write is reported");
  check(store->read(key) == secret, "the run still has the token");
  QSettings().sync();
  check(files_holding(home.path(), secret) == 0, "no file holds the token after a write");
  store->remove(key);
  check(store->read(key).isEmpty(), "removed from the run");
  auto second = rp::dashboard::make_token_store();
  check(second->read(key).isEmpty(), "a new store finds nothing");
  check(files_holding(home.path(), secret) == 0, "no file holds the token");

  if (failures) return EXIT_FAILURE;
  std::cout << "token store: all checks passed\n";
  return EXIT_SUCCESS;
}
