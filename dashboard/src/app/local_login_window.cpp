#include "app/local_login_window.hpp"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include "core/settings_store.hpp"
#include "core/theme.hpp"

namespace rp::dashboard {
namespace {

QString login_stylesheet(bool light) {
  const ThemePalette& palette = palette_for(light ? "parchment" : "velvet");
  return QString::fromLatin1(
             "QDialog { background: %1; color: %2; font-family: 'Inter', Arial, sans-serif; }"
             "QLabel { background: transparent; color: %2; }"
             "#TitleLabel { font-size: 16pt; font-weight: bold; color: %3; }"
             "#LoginNote { color: %4; }"
             "QLineEdit, QComboBox { background: %5; border: 1px solid %6; padding: 8px;"
             " border-radius: 5px; color: %2; }"
             "QComboBox QAbstractItemView { background: %5; color: %2; }"
             "QPushButton { background: %3; color: %7; border: none; padding: 10px 15px;"
             " border-radius: 5px; font-weight: bold; }"
             "QPushButton:hover { background: %8; }"
             "#ThemeButton { background: transparent; color: %3; font-size: 16pt;"
             " padding: 0; border: none; min-width: 30px; max-width: 30px; }")
      .arg(QLatin1String(palette.bg), QLatin1String(palette.text), QLatin1String(palette.accent),
           QLatin1String(palette.text_muted), QLatin1String(palette.bg_input),
           QLatin1String(palette.border), QLatin1String(palette.accent_text),
           QLatin1String(palette.accent_hover));
}

QString account_status_text(AccountStatus status) {
  switch (status) {
    case AccountStatus::kBadName:
      return QStringLiteral(
          "Use an account name of letters, digits, hyphens and underscores (up to 64).");
    case AccountStatus::kExists:
      return QStringLiteral("That account already exists. Sign in instead.");
    case AccountStatus::kUnknown:
      return QStringLiteral("No account with that name. Create it first.");
    case AccountStatus::kBadPassword:
      return QStringLiteral("Wrong password.");
    case AccountStatus::kIo:
      return QStringLiteral("The account file could not be saved.");
    case AccountStatus::kOk:
      return {};
  }
  return QStringLiteral("The account file could not be saved.");
}

}  // namespace

LocalLoginWindow::LocalLoginWindow(LocalAccountStore& accounts, SettingsStore& settings, QWidget* parent)
    : QDialog(parent), accounts_(accounts), settings_(settings) {
  setObjectName(QStringLiteral("localLoginWindow"));
  setWindowTitle(QStringLiteral("Secure Login"));
  setModal(true);
  setFixedSize(450, 360);

  auto* layout = new QVBoxLayout(this);
  layout->setSpacing(16);
  layout->setContentsMargins(24, 20, 24, 20);

  auto* header = new QHBoxLayout;
  title_ = new QLabel(QStringLiteral("Account Login"), this);
  title_->setObjectName(QStringLiteral("TitleLabel"));
  header->addWidget(title_, 1);
  auto* theme = new QPushButton(QStringLiteral("🎨"), this);
  theme->setObjectName(QStringLiteral("ThemeButton"));
  theme->setFixedSize(30, 30);
  theme->setToolTip(QStringLiteral("Toggle light/dark theme"));
  theme->setFlat(true);
  connect(theme, &QPushButton::clicked, this, &LocalLoginWindow::toggle_theme);
  header->addWidget(theme);
  layout->addLayout(header);

  name_ = new QComboBox(this);
  name_->setObjectName(QStringLiteral("loginName"));
  name_->setEditable(true);
  name_->setInsertPolicy(QComboBox::NoInsert);
  for (const LocalAccount& account : accounts_.accounts()) {
    name_->addItem(QString::fromStdString(account.name));
  }
  if (!accounts_.last_id().empty()) name_->setCurrentText(QString::fromStdString(accounts_.last_id()));
  if (name_->lineEdit() != nullptr) {
    name_->lineEdit()->setPlaceholderText(QStringLiteral("Account name"));
  }
  layout->addWidget(name_);

  password_ = new QLineEdit(this);
  password_->setObjectName(QStringLiteral("loginPassword"));
  password_->setEchoMode(QLineEdit::Password);
  password_->setPlaceholderText(QStringLiteral("Password (optional)"));
  layout->addWidget(password_);

  auto* note = new QLabel(
      QStringLiteral("The first account keeps the settings already on this machine. "
                     "A new account starts with its own settings. Catalog access is on for the "
                     "first account and off after that."),
      this);
  note->setObjectName(QStringLiteral("LoginNote"));
  note->setWordWrap(true);
  layout->addWidget(note);

  status_ = new QLabel(this);
  status_->setObjectName(QStringLiteral("loginStatus"));
  status_->setWordWrap(true);
  status_->setTextFormat(Qt::PlainText);
  layout->addWidget(status_);

  auto* buttons = new QHBoxLayout;
  buttons->setSpacing(10);
  create_ = new QPushButton(QStringLiteral("Create Account"), this);
  create_->setObjectName(QStringLiteral("CreateAccountButton"));
  sign_in_ = new QPushButton(QStringLiteral("Sign in"), this);
  sign_in_->setObjectName(QStringLiteral("LoginButton"));
  sign_in_->setDefault(true);
  buttons->addWidget(create_);
  buttons->addWidget(sign_in_);
  layout->addLayout(buttons);

  connect(create_, &QPushButton::clicked, this, &LocalLoginWindow::create_account);
  connect(sign_in_, &QPushButton::clicked, this, &LocalLoginWindow::sign_in);
  connect(password_, &QLineEdit::returnPressed, this, &LocalLoginWindow::sign_in);

  apply_style();
}

void LocalLoginWindow::apply_style() { setStyleSheet(login_stylesheet(light_)); }

void LocalLoginWindow::toggle_theme() {
  light_ = !light_;
  apply_style();
}

void LocalLoginWindow::set_status(const QString& text) { status_->setText(text); }

void LocalLoginWindow::finish(const LocalAccount& account) {
  if (!bind_account_settings(settings_, account)) {
    set_status(QStringLiteral("Could not open this account's settings."));
    return;
  }
  account_ = account;
  password_->clear();
  accept();
}

void LocalLoginWindow::sign_in() {
  const QString name = name_->currentText().trimmed();
  if (name.isEmpty()) {
    set_status(QStringLiteral("Enter an account name."));
    return;
  }
  const AccountResult result =
      accounts_.sign_in(name.toStdString(), password_->text().toStdString());
  password_->clear();
  if (result.status != AccountStatus::kOk) {
    set_status(account_status_text(result.status));
    return;
  }
  finish(result.account);
}

void LocalLoginWindow::create_account() {
  const QString name = name_->currentText().trimmed();
  if (name.isEmpty()) {
    set_status(QStringLiteral("Enter an account name."));
    return;
  }
  const AccountResult result =
      accounts_.create(name.toStdString(), password_->text().toStdString());
  password_->clear();
  if (result.status != AccountStatus::kOk) {
    set_status(account_status_text(result.status));
    return;
  }
  if (name_->findText(name) < 0) name_->addItem(name);
  finish(result.account);
}

}  // namespace rp::dashboard
