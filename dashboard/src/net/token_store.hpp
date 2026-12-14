#pragma once

// Where a signed-in account's token is kept: the system keyring (QtKeychain), or this
// process's memory when there is none. It is never written to a file: a plaintext copy
// would outlive the sign-in and be readable by anything running as this user, which is what
// leaving accounts.json unread is meant to end.

#include <QHash>
#include <QString>

#include <memory>

namespace rp::dashboard {

// The keyring service. Control's own secrets use "coding-assistants".
inline constexpr const char* kKeyringService = "agent-assistants-dashboard";
// Set to "off" to keep tokens in memory only (tests, shared machines).
inline constexpr const char* kKeyringEnv = "CA_DASHBOARD_KEYRING";

class TokenStore {
 public:
  virtual ~TokenStore() = default;
  // Whether a token written now is expected to be there on the next start.
  virtual bool persistent() const = 0;
  // Why not, for the person signing in; empty when persistent.
  virtual QString unavailable_reason() const = 0;
  // Asks the store, if it has not been used yet, whether it works at all.
  virtual void check() {}
  // Empty when there is none.
  virtual QString read(const QString& key) = 0;
  virtual void write(const QString& key, const QString& token) = 0;
  virtual void remove(const QString& key) = 0;
};

// Lives and dies with the process. Also the tests' fake.
class MemoryTokenStore : public TokenStore {
 public:
  explicit MemoryTokenStore(QString reason = QString()) : reason_(std::move(reason)) {}
  bool persistent() const override { return false; }
  QString unavailable_reason() const override { return reason_; }
  QString read(const QString& key) override { return tokens_.value(key); }
  void write(const QString& key, const QString& token) override { tokens_.insert(key, token); }
  void remove(const QString& key) override { tokens_.remove(key); }

 private:
  QString reason_;
  QHash<QString, QString> tokens_;
};

// The keyring, unless CA_DASHBOARD_KEYRING=off or this build has no QtKeychain.
std::unique_ptr<TokenStore> make_token_store();

}  // namespace rp::dashboard
