#include "app/login_dialog.hpp"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#include "net/account_probe.hpp"

namespace rp::dashboard {

using Kind = account::HealthIdentity::Kind;

LoginDialog::LoginDialog(Options options, QWidget* parent) : QDialog(parent), options_(std::move(options)) {
  setObjectName(QStringLiteral("loginDialog"));
  setWindowTitle(tr("Sign in"));
  setMinimumWidth(460);

  auto* layout = new QVBoxLayout(this);
  auto* title = new QLabel(tr("Who is using the dashboard?"), this);
  QFont font = title->font();
  font.setPointSizeF(font.pointSizeF() * 1.3);
  font.setBold(true);
  title->setFont(font);
  layout->addWidget(title);

  status_ = new QLabel(this);
  status_->setObjectName(QStringLiteral("loginStatus"));
  status_->setTextFormat(Qt::PlainText);
  status_->setWordWrap(true);
  layout->addWidget(status_);

  auto* form = new QFormLayout();
  name_ = new QComboBox(this);
  name_->setObjectName(QStringLiteral("loginName"));
  name_->setEditable(true);
  name_->setInsertPolicy(QComboBox::NoInsert);
  name_->addItems(options_.profiles);
  name_->setCurrentText(options_.preselect);
  name_->lineEdit()->setPlaceholderText(tr("Account name"));
  form->addRow(tr("Account"), name_);
  token_edit_ = new QLineEdit(this);
  token_edit_->setObjectName(QStringLiteral("loginToken"));
  token_edit_->setEchoMode(QLineEdit::Password);
  token_edit_->setPlaceholderText(tr("Paste your token (blank uses a saved one)"));
  form->addRow(tr("Token"), token_edit_);
  layout->addLayout(form);

  auto* note = new QLabel(options_.storage_note.isEmpty()
                              ? tr("The token is kept in the system keyring until you log out.")
                              : options_.storage_note + QLatin1Char(' ') +
                                    tr("The token is kept only until the dashboard closes."),
                          this);
  note->setObjectName(QStringLiteral("loginStorageNote"));
  note->setTextFormat(Qt::PlainText);
  note->setWordWrap(true);
  layout->addWidget(note);

  auto* buttons = new QDialogButtonBox(this);
  sign_in_ = buttons->addButton(tr("Sign in"), QDialogButtonBox::AcceptRole);
  sign_in_->setObjectName(QStringLiteral("loginSignIn"));
  sign_in_->setDefault(true);
  retry_ = buttons->addButton(tr("Retry"), QDialogButtonBox::ActionRole);
  retry_->setObjectName(QStringLiteral("loginRetry"));
  if (options_.start_server) {
    start_ = buttons->addButton(tr("Start server"), QDialogButtonBox::ActionRole);
    start_->setObjectName(QStringLiteral("loginStartServer"));
    connect(start_, &QPushButton::clicked, this, [this] {
      set_status(tr("Starting the control server…"));
      options_.start_server();
      retry_timer_->start();
    });
  }
  auto* quit = buttons->addButton(tr("Quit"), QDialogButtonBox::RejectRole);
  quit->setObjectName(QStringLiteral("loginQuit"));
  layout->addWidget(buttons);
  connect(sign_in_, &QPushButton::clicked, this, &LoginDialog::sign_in);
  connect(retry_, &QPushButton::clicked, this, &LoginDialog::probe);
  connect(quit, &QPushButton::clicked, this, &QDialog::reject);

  // While the server does not answer, keep asking: it may still be starting.
  retry_timer_ = new QTimer(this);
  retry_timer_->setInterval(1500);
  connect(retry_timer_, &QTimer::timeout, this, &LoginDialog::probe);

  set_ready(false);
  set_status(tr("Contacting the control server…"));
  QTimer::singleShot(0, this, &LoginDialog::probe);
}

void LoginDialog::set_status(const QString& text) { status_->setText(text); }

void LoginDialog::set_ready(bool ready) {
  sign_in_->setEnabled(ready);
  name_->setEnabled(ready);
  token_edit_->setEnabled(ready);
  retry_->setVisible(!ready);
  if (start_) start_->setVisible(!ready);
  if (ready) token_edit_->setFocus();
}

// True when nothing can be signed in to; says why. Keeps asking until it can.
bool LoginDialog::report_unusable(const account::HealthIdentity& who) {
  if (who.kind != Kind::kUnreachable && who.kind != Kind::kNotControl) return false;
  const QString origin = QString::fromStdString(options_.url.origin);
  set_ready(false);
  set_status(who.kind == Kind::kUnreachable
                 ? tr("The control server at %1 cannot be reached. Retry, or quit.").arg(origin)
                 : tr("Something else answers at %1, not the control server. No token was sent to it.").arg(origin));
  retry_timer_->start();
  return true;
}

void LoginDialog::probe() {
  if (busy_) return;
  busy_ = true;
  probe_identity(options_.url, QString(), this, [this](const account::HealthIdentity& who) {
    busy_ = false;
    if (report_unusable(who)) return;
    retry_timer_->stop();
    if (options_.hand_back_when_answered) {
      done(kServerAnswered);
      return;
    }
    if (who.kind == Kind::kNoAccounts) {
      identity_ = who;
      accept();
      return;
    }
    set_ready(true);
    set_status(options_.message.isEmpty() ? tr("Choose your account and paste its token.") : options_.message);
  });
}

void LoginDialog::sign_in() {
  if (busy_) return;
  const QString name = name_->currentText().trimmed();
  const bool typed = !token_edit_->text().trimmed().isEmpty();
  QString token = QString::fromStdString(account::clean_token(token_edit_->text().toStdString()));
  if (typed && token.isEmpty()) {
    set_status(tr("That is not a token: it has spaces or characters a token cannot have."));
    return;
  }
  busy_ = true;
  sign_in_->setEnabled(false);
  bool saved = false;
  if (token.isEmpty() && account::valid_account_name(name.toStdString()) && options_.saved_token) {
    token = options_.saved_token(name);
    saved = !token.isEmpty();
  }
  if (token.isEmpty()) {
    busy_ = false;
    sign_in_->setEnabled(true);
    set_status(name.isEmpty() ? tr("Paste your account's token.")
                              : tr("No saved token for %1. Paste it.").arg(name));
    return;
  }
  set_status(tr("Checking the token…"));
  probe_identity(options_.url, token, this, [this, name, token, saved](const account::HealthIdentity& who) {
    busy_ = false;
    sign_in_->setEnabled(true);
    if (report_unusable(who)) return;
    if (who.kind == Kind::kSignInNeeded) {
      if (saved && options_.forget_token) options_.forget_token(name);
      token_edit_->clear();
      token_edit_->setFocus();
      set_status(tr("Not accepted: the token is wrong or was rotated, or the account is disabled."));
      return;
    }
    identity_ = who;
    token_ = token;
    accept();
  });
}

}  // namespace rp::dashboard
