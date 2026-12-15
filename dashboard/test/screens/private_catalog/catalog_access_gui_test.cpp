#include "../ca_tasks/fake_control.hpp"
#include "core/local_account.hpp"
#include "screens/private_catalog/private_catalog_screen.hpp"
#include "support/isolated_settings.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QTest>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>

namespace fs = std::filesystem;
using rp::dashboard::private_catalog::PrivateCatalogWidget;

namespace {

int g_failures = 0;
const QByteArray kGrant = R"({"mode":"synthetic","lease":"fixture-lease","expires_in":300})";

void check(bool ok, const std::string& what) {
  if (!ok) {
    std::cerr << "FAIL: " << what << "\n";
    ++g_failures;
  }
}

bool wait_for(const std::function<bool()>& ready, int ms) {
  QElapsedTimer timer;
  timer.start();
  while (timer.elapsed() < ms) {
    QCoreApplication::processEvents();
    if (ready()) return true;
    QTest::qWait(15);
  }
  return ready();
}

void save_shot(QWidget* widget, const QString& path) {
  QDir().mkpath(QFileInfo(path).absolutePath());
  widget->resize(720, 420);
  QTest::qWait(30);
  const QPixmap shot = widget->grab();
  check(!shot.isNull() && shot.save(path, "PNG"), "write " + path.toStdString());
  std::cout << "screenshot=" << path.toStdString() << " " << shot.width() << "x" << shot.height()
            << "\n";
}

fs::path write_key(const fs::path& root) {
  const fs::path file = root / "catalog.key";
  std::ofstream out(file, std::ios::binary);
  out << std::string(32, '\xA5');
  return file;
}

}  // namespace

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  app.setQuitOnLastWindowClosed(false);
  qunsetenv("RP_CATALOG_SESSION_ORIGIN");
  qunsetenv("RP_CATALOG_SESSION_TOKEN");
  qunsetenv("RP_CATALOG_SESSION_MODE");

  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  const fs::path root = fs::temp_directory_path() / ("rp-dash-catalog-" + std::to_string(stamp));
  fs::create_directories(root);
  const fs::path key = write_key(root);
  const QString shots = QStringLiteral("/home/pkhunter/RoguePlay-Data/screenshots/grok/dash-accounts");

  {
    rp::dashboard::test::FakeControl origin;
    rp::dashboard::ApiClient api(
        {rp::dashboard::validate_control_url("http://127.0.0.1:" + std::to_string(origin.port())).url,
         {}});
    origin.reply("POST /private/provenance/unlock", 200, kGrant);
    origin.reply("POST /private/provenance/query", 200, R"({"counts":{},"cards":[],"refs":[]})");
    origin.reply("POST /private/provenance/lock", 200, "{}");
    origin.delay("POST /private/provenance/watch", 30000);
    origin.reply("POST /private/provenance/watch", 200, "{}");
    PrivateCatalogWidget panel;
    panel.set_api(&api);
    panel.apply_local_access(true, key.string(), [](bool) {});
    panel.show();
    auto* status = panel.findChild<QLabel*>("catalogStatus");
    const bool opened = wait_for(
        [&] {
          return origin.count("POST", "/private/provenance/unlock") >= 1 && status &&
                 status->text().contains(QStringLiteral("Unlocked"));
        },
        2000);
    check(opened, "catalog access on auto-unlocks");
    check(status && !status->text().contains(QChar(0xA5)), "status does not contain key material");
    auto* lock = panel.findChild<QPushButton*>("catalogRelock");
    check(lock && lock->isVisible(), "manual lock stays in the toolbar");
    save_shot(&panel, shots + QStringLiteral("/references-unlocked.png"));
    if (lock) lock->click();
    check(status && status->text().contains(QStringLiteral("Locked")), "manual lock closes the catalog");
  }
  {
    rp::dashboard::test::FakeControl origin;
    rp::dashboard::ApiClient api(
        {rp::dashboard::validate_control_url("http://127.0.0.1:" + std::to_string(origin.port())).url,
         {}});
    origin.reply("POST /private/provenance/unlock", 200, kGrant);
    PrivateCatalogWidget panel;
    panel.set_api(&api);
    panel.apply_local_access(false, key.string(), [](bool) {});
    panel.show();
    QTest::qWait(200);
    check(origin.count("POST", "/private/provenance/unlock") == 0, "access off does not unlock");
    auto* status = panel.findChild<QLabel*>("catalogStatus");
    check(status && status->text().contains(QStringLiteral("Locked")), "access off stays locked");
    auto* unlock = panel.findChild<QPushButton*>("catalogUnlock");
    if (unlock) unlock->click();
    QTest::qWait(100);
    check(origin.count("POST", "/private/provenance/unlock") == 0, "unlock click does nothing without access");
    save_shot(&panel, shots + QStringLiteral("/references-locked.png"));
  }

  fs::remove_all(root);
  if (g_failures != 0) {
    std::cerr << g_failures << " failure(s)\n";
    return 1;
  }
  std::cout << "catalog_access_gui_test ok\n";
  return 0;
}
