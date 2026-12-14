// net/token_store with the session bus unreachable: the token is served from memory, the
// store says why it will not be kept, and no file anywhere under a temporary home holds it.
//
// The checks run twice, in a child process each time: with libsecret as installed, and with it
// hidden from the loader. Hidden, QtKeychain takes its KWallet backend, the one that falls
// back to a plaintext settings file: with setInsecureFallback(true) the token lands in a file
// there and this fails.

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QProcess>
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

// The checks themselves, in a process whose environment was set up by run_in().
int inside(const QString& home) {
  const QByteArray secret = "AA-TEST-EVENT-not-a-real-token-8f31c2";
  const QString key = "lead@loopback:1|" + home;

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
  auto unused = rp::dashboard::make_token_store();
  unused->check();
  check(!unused->persistent() && !unused->unavailable_reason().isEmpty(),
        "a keyring that cannot be reached is known before anything is written");
  check(store->read(key).isEmpty(), "nothing saved yet");
  store->write(key, secret);
  check(!store->persistent() && !store->unavailable_reason().isEmpty(), "a failed write is reported");
  check(store->read(key) == secret, "the run still has the token");
  QSettings().sync();
  check(files_holding(home, secret) == 0, "no file holds the token after a write");
  store->remove(key);
  check(store->read(key).isEmpty(), "removed from the run");
  auto second = rp::dashboard::make_token_store();
  check(second->read(key).isEmpty(), "a new store finds nothing");
  check(files_holding(home, secret) == 0, "no file holds the token");
  return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}

// Runs inside() in a child with its own empty home. The environment is set before Qt or GLib
// read any of it, so nothing can reach the real keyring or home.
int run_in(const QString& program, bool hide_libsecret) {
  QTemporaryDir home;
  if (!home.isValid()) return EXIT_FAILURE;
  QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
  for (const auto& [name, sub] : {std::pair<const char*, const char*>{"HOME", "/home"},
                                  {"XDG_CONFIG_HOME", "/config"},
                                  {"XDG_DATA_HOME", "/data"},
                                  {"XDG_CACHE_HOME", "/cache"},
                                  {"XDG_RUNTIME_DIR", "/runtime"}}) {
    QDir().mkpath(home.path() + QLatin1String(sub));
    env.insert(name, home.path() + QLatin1String(sub));
  }
  QFile::setPermissions(home.path() + "/runtime", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
  env.insert("DBUS_SESSION_BUS_ADDRESS", "unix:path=/nonexistent");
  // QtKeychain picks its backend by desktop and by whether libsecret loads.
  env.insert("XDG_CURRENT_DESKTOP", "KDE");
  env.insert("KDE_SESSION_VERSION", "6");
  env.remove("DESKTOP_SESSION");
  if (hide_libsecret) {
    // A file the loader finds first and cannot load.
    QDir().mkpath(home.path() + "/nolib");
    QFile junk(home.path() + "/nolib/libsecret-1.so.0");
    if (!junk.open(QIODevice::WriteOnly) || junk.write("not a library\n") < 0) return EXIT_FAILURE;
    env.insert("LD_LIBRARY_PATH", home.path() + "/nolib:" + env.value("LD_LIBRARY_PATH"));
  }

  QProcess child;
  child.setProcessEnvironment(env);
  child.setProcessChannelMode(QProcess::ForwardedChannels);
  child.start(program, {QStringLiteral("--inside"), home.path()});
  if (!child.waitForFinished(90000) || child.exitStatus() != QProcess::NormalExit) return EXIT_FAILURE;
  return child.exitCode();
}

}  // namespace

int main(int argc, char** argv) {
  QCoreApplication app(argc, argv);
  app.setApplicationName("ca-dashboard-token-store-test");
  app.setOrganizationName("CodingAssistants");
  const QStringList args = app.arguments();
  if (args.size() == 3 && args[1] == "--inside") return inside(args[2]);

  for (const bool hide_libsecret : {false, true}) {
    const int code = run_in(app.applicationFilePath(), hide_libsecret);
    if (code != EXIT_SUCCESS) {
      if (code != 77) std::cerr << "FAIL: with libsecret " << (hide_libsecret ? "hidden" : "installed") << "\n";
      return code;
    }
  }
  std::cout << "token store: all checks passed\n";
  return EXIT_SUCCESS;
}
