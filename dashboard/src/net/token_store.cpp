#include "net/token_store.hpp"

#include <QtGlobal>

#ifdef RP_HAS_QTKEYCHAIN
#include <QEventLoop>
#include <QTimer>

#include <functional>

#include <qt6keychain/keychain.h>
#endif

namespace rp::dashboard {

#ifdef RP_HAS_QTKEYCHAIN
namespace {

// Long enough to type the password of a locked keyring.
constexpr int kKeyringTimeoutMs = 60000;

// The keyring, with a copy in memory so a keyring that refuses a write still serves the run.
class KeychainTokenStore : public TokenStore {
 public:
  bool persistent() const override { return error_.isEmpty(); }
  QString unavailable_reason() const override { return error_; }

  // A read of an entry nothing writes: "not found" means the keyring answers.
  void check() override {
    run(new QKeychain::ReadPasswordJob(QLatin1String(kKeyringService)), QStringLiteral("availability-check"), {});
  }

  QString read(const QString& key) override {
    if (const QString held = memory_.read(key); !held.isEmpty()) return held;
    auto* job = new QKeychain::ReadPasswordJob(QLatin1String(kKeyringService));
    QString token;
    run(job, key, [&token, job] { token = job->textData(); });
    return token;
  }

  void write(const QString& key, const QString& token) override {
    memory_.write(key, token);
    auto* job = new QKeychain::WritePasswordJob(QLatin1String(kKeyringService));
    job->setTextData(token);
    run(job, key, {});
  }

  void remove(const QString& key) override {
    memory_.remove(key);
    run(new QKeychain::DeletePasswordJob(QLatin1String(kKeyringService)), key, {});
  }

 private:
  // Runs one job to its end. The job deletes itself, also when it outlives the wait.
  void run(QKeychain::Job* job, const QString& key, const std::function<void()>& on_success) {
    job->setKey(key);
    // Without a keyring QtKeychain may otherwise write the token to a settings file.
    job->setInsecureFallback(false);
    QEventLoop loop;
    bool done = false;
    QObject::connect(job, &QKeychain::Job::finished, &loop, [&](QKeychain::Job* finished) {
      done = true;
      if (finished->error() == QKeychain::NoError) {
        error_.clear();
        if (on_success) on_success();
      } else if (finished->error() == QKeychain::EntryNotFound) {
        error_.clear();
      } else {
        error_ = QStringLiteral("The system keyring is not usable (%1).").arg(finished->errorString());
      }
      loop.quit();
    });
    QTimer::singleShot(kKeyringTimeoutMs, &loop, &QEventLoop::quit);
    job->start();
    if (!done) loop.exec();
    if (!done) error_ = QStringLiteral("The system keyring did not answer.");
  }

  MemoryTokenStore memory_;
  QString error_;
};

}  // namespace
#endif

std::unique_ptr<TokenStore> make_token_store() {
  if (qgetenv(kKeyringEnv) == "off") {
    return std::make_unique<MemoryTokenStore>(QStringLiteral("The system keyring is turned off (CA_DASHBOARD_KEYRING)."));
  }
#ifdef RP_HAS_QTKEYCHAIN
  return std::make_unique<KeychainTokenStore>();
#else
  return std::make_unique<MemoryTokenStore>(QStringLiteral("This build has no system keyring support."));
#endif
}

}  // namespace rp::dashboard
