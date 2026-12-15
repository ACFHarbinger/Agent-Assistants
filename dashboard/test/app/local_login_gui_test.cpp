#include "app/local_login_window.hpp"
#include "core/local_account.hpp"
#include "core/settings_store.hpp"
#include "support/isolated_settings.hpp"

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QLabel>
#include <QLineEdit>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

#include <filesystem>
#include <fstream>
#include <iostream>

namespace fs = std::filesystem;
using rp::dashboard::AccountStatus;
using rp::dashboard::LocalAccountStore;
using rp::dashboard::LocalLoginWindow;
using rp::dashboard::SettingsStore;

namespace {

int g_failures = 0;

void check(bool ok, const std::string& what) {
  if (!ok) {
    std::cerr << "FAIL: " << what << "\n";
    ++g_failures;
  }
}

void save_shot(QWidget* widget) {
  const QString shots = qEnvironmentVariable("RP_DASHBOARD_TEST_SHOTS");
  if (shots.isEmpty()) return;
  if (!QDir().mkpath(shots)) {
    check(false, "create screenshot directory");
    return;
  }
  const QString path = QDir(shots).absoluteFilePath(QStringLiteral("login-window.png"));
  QTest::qWait(30);
  const QPixmap shot = widget->grab();
  check(!shot.isNull() && shot.save(path, "PNG"), "write " + path.toStdString());
  std::cout << "screenshot=" << path.toStdString() << " " << shot.width() << "x" << shot.height()
            << "\n";
}

}  // namespace

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QTemporaryDir tmp;
  if (!tmp.isValid()) return 1;
  const fs::path root(tmp.path().toStdString());
  const QString legacy = tmp.filePath(QStringLiteral("config"));
  qputenv("XDG_CONFIG_HOME", legacy.toUtf8());
  QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, legacy);
  QApplication app(argc, argv);
  app.setOrganizationName(QStringLiteral("AccountTest"));
  app.setApplicationName(QStringLiteral("test-dashboard"));
  app.setQuitOnLastWindowClosed(false);
  const auto search = app.applicationName() + QStringLiteral("-search");
  QSettings().setValue("review/positions/test", 9);
  QSettings(app.organizationName(), search).setValue("search.queryPresets", "saved");

  {
    SettingsStore settings(SettingsStore::default_path(root));
    settings.load();
    settings.set_string("ui.theme", "obsidian");
    settings.save();
    LocalAccountStore accounts(root);
    LocalLoginWindow window(accounts, settings);
    window.show();
    auto* name = window.findChild<QComboBox*>("loginName");
    auto* password = window.findChild<QLineEdit*>("loginPassword");
    auto* create = window.findChild<QPushButton*>("CreateAccountButton");
    check(name && password && create, "login fields exist");
    check(window.windowTitle() == "Secure Login", "window title matches the login screen");
    if (name && password && create) {
      name->setCurrentText(QStringLiteral("ada"));
      password->clear();
      save_shot(&window);
      password->setText(QStringLiteral("secret"));
      create->click();
      check(window.result() == QDialog::Accepted, "create account signs in");
      check(password->text().isEmpty(), "clear password after creation");
    }
    check(accounts.find("ada") != nullptr && accounts.find("ada")->catalog_access,
          "created account is the operator");
    check(settings.account() == "ada", "settings follow the signed-in account");
    check(settings.get_string("ui.theme") == "obsidian", "create keeps the existing theme");
    check(QSettings().value("review/positions/test").toInt() == 9, "first account takes Review positions");
    check(QSettings(app.organizationName(), search).value("search.queryPresets") == "saved",
          "first account takes Search presets");
    QSettings().setValue("review/positions/test", 12);
  }
  {
    SettingsStore settings(SettingsStore::default_path(root));
    settings.load();
    LocalAccountStore accounts(root);
    LocalLoginWindow window(accounts, settings);
    window.show();
    auto* name = window.findChild<QComboBox*>("loginName");
    auto* password = window.findChild<QLineEdit*>("loginPassword");
    auto* sign_in = window.findChild<QPushButton*>("LoginButton");
    auto* status = window.findChild<QLabel*>("loginStatus");
    if (name && password && sign_in && status) {
      check(name->currentText() == "ada", "last login is selected on restart");
      password->setText(QStringLiteral("nope"));
      sign_in->click();
      check(window.result() != QDialog::Accepted, "wrong password stays on the screen");
      check(password->text().isEmpty(), "clear rejected password");
      check(status->text() == "Wrong password.", "wrong password is reported without the secret");
      check(!status->text().contains(QStringLiteral("secret")), "status does not echo a password");
      password->setText(QStringLiteral("secret"));
      QTest::keyClick(password, Qt::Key_Return);
      check(window.result() == QDialog::Accepted, "sign in accepts the password");
      check(status->text().isEmpty(), "Return signs in without a second submission");
      check(QSettings().value("review/positions/test").toInt() == 12, "first login migrates only once");
    } else {
      check(false, "sign-in controls exist");
    }
  }
  {
    SettingsStore settings(SettingsStore::default_path(root));
    settings.load();
    LocalAccountStore accounts(root);
    LocalLoginWindow window(accounts, settings);
    window.show();
    auto* name = window.findChild<QComboBox*>("loginName");
    auto* password = window.findChild<QLineEdit*>("loginPassword");
    auto* create = window.findChild<QPushButton*>("CreateAccountButton");
    if (name && password && create) {
      password->setText(QStringLiteral("secret"));
      name->setCurrentText(QStringLiteral("bea"));
      check(password->text().isEmpty(), "changing account clears the previous password");
      create->click();
      check(window.result() == QDialog::Accepted, "second account signs in without a password");
    }
    const auto* bea = accounts.find("bea");
    check(bea != nullptr && !bea->catalog_access, "new account catalog access is off");
    check(settings.value("ui.theme") == "velvet", "new account does not take ada's theme");
    check(!QSettings().contains("review/positions/test"), "no inherited Review positions");
    check(!QSettings(app.organizationName(), search).contains("search.queryPresets"),
          "no inherited Search presets");
    QSettings().setValue("review/positions/test", 27);
    check(settings.set_account("ada"), "switch back");
    check(settings.get_string("ui.theme") == "obsidian", "ada's theme survived the second account");
  }

  {
    SettingsStore settings(SettingsStore::default_path(root));
    settings.load();
    LocalAccountStore accounts(root);
    LocalLoginWindow window(accounts, settings);
    window.show();
    auto* name = window.findChild<QComboBox*>("loginName");
    auto* sign_in = window.findChild<QPushButton*>("LoginButton");
    check(name && name->currentText() == "bea" && name->currentIndex() == 1,
          "last account is selected in the list");
    if (sign_in) sign_in->click();
    check(window.result() == QDialog::Accepted && settings.account() == "bea",
          "passwordless account survives a relaunch");
    check(QSettings().value("review/positions/test").toInt() == 27, "Review positions persist for bea");
  }
  {
    std::ofstream(root / "dashboard/local-accounts.json") << "invalid";
    SettingsStore settings(SettingsStore::default_path(root));
    LocalAccountStore accounts(root);
    LocalLoginWindow window(accounts, settings);
    auto* create = window.findChild<QPushButton*>("CreateAccountButton");
    auto* sign_in = window.findChild<QPushButton*>("LoginButton");
    check(create && !create->isEnabled() && sign_in && !sign_in->isEnabled(),
          "an unreadable account file cannot be overwritten by a new account");
  }
  if (g_failures != 0) {
    std::cerr << g_failures << " failure(s)\n";
    return 1;
  }
  std::cout << "local_login_gui_test ok\n";
  return 0;
}
