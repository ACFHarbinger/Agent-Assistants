#include "app/local_login_window.hpp"
#include "core/local_account.hpp"
#include "core/settings_store.hpp"
#include "support/isolated_settings.hpp"

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QPixmap>
#include <QPushButton>
#include <QTest>

#include <chrono>
#include <filesystem>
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

void save_shot(QWidget* widget, const QString& path) {
  QDir().mkpath(QFileInfo(path).absolutePath());
  widget->resize(450, 360);
  QTest::qWait(30);
  const QPixmap shot = widget->grab();
  check(!shot.isNull() && shot.save(path, "PNG"), "write " + path.toStdString());
  std::cout << "screenshot=" << path.toStdString() << " " << shot.width() << "x" << shot.height()
            << "\n";
}

}  // namespace

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  app.setQuitOnLastWindowClosed(false);
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  const fs::path root = fs::temp_directory_path() / ("rp-dash-login-" + std::to_string(stamp));
  fs::create_directories(root);
  const QString shots = QStringLiteral("/home/pkhunter/RoguePlay-Data/screenshots/grok/dash-accounts");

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
      save_shot(&window, shots + QStringLiteral("/login-window.png"));
      password->setText(QStringLiteral("secret"));
      create->click();
      check(window.result() == QDialog::Accepted, "create account signs in");
    }
    check(accounts.find("ada") != nullptr && accounts.find("ada")->catalog_access,
          "created account is the operator");
    check(settings.account() == "ada", "settings follow the signed-in account");
    check(settings.get_string("ui.theme") == "obsidian", "create keeps the existing theme");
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
      name->setCurrentText(QStringLiteral("ada"));
      password->setText(QStringLiteral("nope"));
      sign_in->click();
      check(window.result() != QDialog::Accepted, "wrong password stays on the screen");
      check(status->text() == "Wrong password.", "wrong password is reported without the secret");
      check(!status->text().contains(QStringLiteral("secret")), "status does not echo a password");
      password->setText(QStringLiteral("secret"));
      sign_in->click();
      check(window.result() == QDialog::Accepted, "sign in accepts the password");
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
      name->setCurrentText(QStringLiteral("bea"));
      password->clear();
      create->click();
      check(window.result() == QDialog::Accepted, "second account signs in without a password");
    }
    const auto* bea = accounts.find("bea");
    check(bea != nullptr && !bea->catalog_access, "new account catalog access is off");
    check(settings.value("ui.theme") == "velvet", "new account does not take ada's theme");
    check(settings.set_account("ada"), "switch back");
    check(settings.get_string("ui.theme") == "obsidian", "ada's theme survived the second account");
  }

  fs::remove_all(root);
  if (g_failures != 0) {
    std::cerr << g_failures << " failure(s)\n";
    return 1;
  }
  std::cout << "local_login_gui_test ok\n";
  return 0;
}
