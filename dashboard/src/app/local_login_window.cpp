#include "app/local_login_window.hpp"

#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QVBoxLayout>

#include "core/settings_store.hpp"
#include "core/theme.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard {
namespace {

// Review drafts and Search presets still use default native QSettings,
// independently of LayoutStore. Publish the first operator's two files
// together, before any screen constructs a QSettings object.
bool bind_qsettings(const LocalAccountStore& store, const LocalAccount& account) {
  const auto dir = account_layout_path(store.data_root(), account.id).parent_path() / "qt";
  const QString path = QFileInfo(QString::fromStdString(dir.string())).absoluteFilePath();
  if (!QDir(path).exists()) {
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) return false;
    QTemporaryDir staging(path + QStringLiteral(".XXXXXX"));
    if (!staging.isValid()) return false;
    if (account.adopt_settings) {
      const auto org = QCoreApplication::organizationName();
      const auto app = QCoreApplication::applicationName();
      const QString dest = staging.filePath(org);
      if (!QDir().mkpath(dest)) return false;
      for (const QString& name : {app, app + QStringLiteral("-search")}) {
        const QFileInfo source(QSettings(org, name).fileName());
        if (source.exists() &&
            !QFile::copy(source.filePath(), QDir(dest).filePath(source.fileName()))) {
          return false;
        }
      }
    }
    if (QDir().rename(staging.path(), path)) {
      staging.setAutoRemove(false);
    } else if (!QDir(path).exists()) {
      return false;
    }
  }
  QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, path);
  return true;
}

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
          "Use 1–64 letters, digits, hyphens or underscores. The name “local” is reserved.");
    case AccountStatus::kExists:
      return QStringLiteral("That account already exists. Sign in instead.");
    case AccountStatus::kUnknown:
      return QStringLiteral("No account with that name. Create it first.");
    case AccountStatus::kBadPassword:
      return QStringLiteral("Wrong password.");
    case AccountStatus::kIo:
      return QStringLiteral("Could not open or save this account. Check the dashboard folder.");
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
  setMinimumSize(450, 360);

  auto* layout = new QVBoxLayout(this);
  ui::theme_gaps(this, layout, "space_xxl", {"space_xxxl", "20"});

  auto* header = new QHBoxLayout;
  title_ = new QLabel(QStringLiteral("Account Login"), this);
  title_->setObjectName(QStringLiteral("TitleLabel"));
  header->addWidget(title_, 1);
  auto* theme = new QPushButton(QStringLiteral("🎨"), this);
  theme->setObjectName(QStringLiteral("ThemeButton"));
  theme->setFixedSize(30, 30);
  theme->setToolTip(QStringLiteral("Toggle light/dark theme"));
  theme->setFlat(true);
  theme->setAutoDefault(false);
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
  const int last = name_->findText(QString::fromStdString(accounts_.last_id()));
  if (last >= 0) name_->setCurrentIndex(last);
  if (name_->lineEdit() != nullptr) {
    name_->lineEdit()->setPlaceholderText(QStringLiteral("Account name"));
  }
  layout->addWidget(name_);

  password_ = new QLineEdit(this);
  password_->setObjectName(QStringLiteral("loginPassword"));
  password_->setEchoMode(QLineEdit::Password);
  password_->setPlaceholderText(QStringLiteral("Password (optional)"));
  layout->addWidget(password_);

  auto* note = new QLabel(accounts_.accounts().empty()
                              ? QStringLiteral("Your first account keeps this dashboard’s settings "
                                               "and has access to References.")
                              : QStringLiteral("Pick an account to sign in or type a new name. "
                                               "New accounts start with separate settings and "
                                               "no access to References."), this);
  note->setObjectName(QStringLiteral("LoginNote"));
  note->setWordWrap(true);
  layout->addWidget(note);

  status_ = new QLabel(this);
  status_->setObjectName(QStringLiteral("loginStatus"));
  status_->setWordWrap(true);
  status_->setTextFormat(Qt::PlainText);
  layout->addWidget(status_);

  auto* buttons = new QHBoxLayout;
  ui::theme_gaps(this, buttons, "space_lg");
  create_ = new QPushButton(QStringLiteral("Create Account"), this);
  create_->setObjectName(QStringLiteral("CreateAccountButton"));
  sign_in_ = new QPushButton(QStringLiteral("Sign in"), this);
  sign_in_->setObjectName(QStringLiteral("LoginButton"));
  create_->setDefault(accounts_.accounts().empty());
  sign_in_->setDefault(!accounts_.accounts().empty());
  buttons->addWidget(create_);
  buttons->addWidget(sign_in_);
  layout->addLayout(buttons);

  connect(create_, &QPushButton::clicked, this, &LocalLoginWindow::create_account);
  connect(sign_in_, &QPushButton::clicked, this, &LocalLoginWindow::sign_in);
  // QDialog already invokes the default button on Return. A second connection
  // would submit twice, including once with the just-cleared password.
  connect(name_, &QComboBox::currentTextChanged, this, [this]() {
    password_->clear();
    status_->clear();
  });
  if (accounts_.broken()) {
    name_->setEnabled(false);
    password_->setEnabled(false);
    create_->setEnabled(false);
    sign_in_->setEnabled(false);
    set_status(QStringLiteral("Could not read local-accounts.json. Check the file or restore a backup."));
  }

  apply_style();
}

void LocalLoginWindow::apply_style() { setStyleSheet(login_stylesheet(light_)); }

void LocalLoginWindow::toggle_theme() {
  light_ = !light_;
  apply_style();
}

void LocalLoginWindow::set_status(const QString& text) { status_->setText(text); }

void LocalLoginWindow::finish(const LocalAccount& account) {
  if (!bind_account_settings(settings_, account) || !bind_qsettings(accounts_, account)) {
    set_status(QStringLiteral("The account exists. Check its settings folder and sign in again."));
    sign_in_->setDefault(true);
    return;
  }
  account_ = account;
  password_->clear();
  status_->clear();
  accept();
}

void LocalLoginWindow::sign_in() {
  const QString name = name_->currentText().trimmed();
  if (name.isEmpty()) {
    password_->clear();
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
    password_->clear();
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
