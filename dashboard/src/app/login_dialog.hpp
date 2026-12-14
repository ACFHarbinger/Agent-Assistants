#pragma once

// The account chooser shown once accounts exist and nothing yet says who is using the
// dashboard: an account name, its token (masked), sign in or quit. The server says whose
// token it is; the picked name only finds a saved one.

#include <QDialog>
#include <QString>
#include <QStringList>

#include <functional>

#include "core/account.hpp"
#include "core/url_policy.hpp"

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTimer;

namespace rp::dashboard {

class LoginDialog : public QDialog {
  Q_OBJECT

 public:
  struct Options {
    ParsedControlUrl url;
    QStringList profiles;                                      // names signed in here before
    QString preselect;                                         // the one to show
    QString message;                                           // why the chooser is back
    QString storage_note;                                      // why a token will not be kept
    std::function<QString(const QString& name)> saved_token;   // "" when none
    std::function<void(const QString& name)> forget_token;     // the saved one was refused
    std::function<void()> start_server;                        // empty: no such button
    // Close with kServerAnswered once the server answers, so the caller can try the tokens
    // it already holds before asking the person.
    bool hand_back_when_answered = false;
  };

  // exec() result besides Accepted and Rejected.
  static constexpr int kServerAnswered = 2;

  explicit LoginDialog(Options options, QWidget* parent = nullptr);

  // After accept(): who the server says it is, or kNoAccounts when it has none.
  const account::HealthIdentity& identity() const { return identity_; }
  const QString& token() const { return token_; }

 private:
  void probe();
  void sign_in();
  void set_ready(bool ready);
  void set_status(const QString& text);
  bool report_unusable(const account::HealthIdentity& who);

  Options options_;
  account::HealthIdentity identity_;
  QString token_;
  QComboBox* name_ = nullptr;
  QLineEdit* token_edit_ = nullptr;
  QLabel* status_ = nullptr;
  QPushButton* sign_in_ = nullptr;
  QPushButton* retry_ = nullptr;
  QPushButton* start_ = nullptr;
  QTimer* retry_timer_ = nullptr;
  bool busy_ = false;
};

}  // namespace rp::dashboard
