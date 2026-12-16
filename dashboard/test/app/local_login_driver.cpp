// Loaded only by run_account_session_test.py into the real offscreen dashboard.
// The fake control server checks the accepted marker before it binds its port.
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QGenericPlugin>
#include <QLineEdit>
#include <QMainWindow>
#include <QPushButton>
#include <QTimer>

class LocalLoginDriver final : public QGenericPlugin {
  Q_OBJECT
  Q_PLUGIN_METADATA(IID QGenericPluginFactoryInterface_iid FILE "local_login_driver.json")

 public:
  QObject* create(const QString&, const QString&) override {
    const QDir root = QDir::current();
    const QString step = qEnvironmentVariable("AA_LOGIN_STEP");
    if (timer_ || (step != "create" && step != "signin") || !root.exists(step) ||
        !root.dirName().startsWith("account_session_") ||
        qEnvironmentVariable("CA_HOME") != root.filePath("ca") ||
        qEnvironmentVariable("HOME") != root.filePath("home") ||
        qEnvironmentVariable("CA_REPO") != root.filePath("repo") ||
        qgetenv("CA_DASHBOARD_KEYRING") != "off" || qgetenv("QT_QPA_PLATFORM") != "offscreen") {
      return nullptr;
    }
    creating_ = step == "create";
    run_ = QDir(root.filePath(step));
    timer_ = new QTimer(this);
    connect(timer_, &QTimer::timeout, this, &LocalLoginDriver::poll);
    timer_->start(100);
    return timer_;
  }

 private:
  void login(QDialog* dialog) {
    const QString account = QStringLiteral("session-test");
    auto* names = dialog->findChild<QComboBox*>("loginName");
    auto* password = dialog->findChild<QLineEdit*>("loginPassword");
    auto* action = dialog->findChild<QPushButton*>(creating_ ? "CreateAccountButton" : "LoginButton");
    if (!names || !password || !action || !action->isEnabled() ||
        QFile::exists("ca/dashboard/control_server.pid") || run_.exists("started")) {
      qWarning("Local login unavailable or control already started");
      dialog->reject();
      return;
    }
    if (creating_) {
      if (names->count() != 0) return dialog->reject();
      names->setCurrentText(account);
    } else {
      const int row = names->findText(account);
      if (row < 0 || names->count() != 1) {
        qWarning("Created account missing on relaunch");
        return dialog->reject();
      }
      names->setCurrentIndex(row);
    }
    password->setText(QStringLiteral("test-only"));
    action->click();
    if (dialog->result() != QDialog::Accepted) return dialog->reject();
    submitted_ = QFile(run_.filePath("accepted")).open(QIODevice::WriteOnly | QIODevice::NewOnly);
  }

  void poll() {
    for (auto* window : QApplication::topLevelWidgets()) {
      if (!window->isVisible()) continue;
      if (!submitted_ && window->objectName() == "localLoginWindow") {
        if (auto* dialog = qobject_cast<QDialog*>(window)) return login(dialog);
      }
      if (submitted_ && qobject_cast<QMainWindow*>(window) && run_.exists("healthy")) {
        timer_->stop();
        // The test reads the marker; a failed open leaves it missing and the test fails there.
        if (!QFile(run_.filePath("opened")).open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
          qWarning("local_login_driver: could not write the opened marker");
        }
        window->close();
        return;
      }
    }
  }

  QDir run_;
  QTimer* timer_ = nullptr;
  bool creating_ = false;
  bool submitted_ = false;
};

#include "local_login_driver.moc"
