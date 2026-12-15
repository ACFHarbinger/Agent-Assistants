#include "../ca_tasks/fake_control.hpp"
#include "core/local_account.hpp"
#include "screens/private_catalog/private_catalog_controls.hpp"
#include "screens/private_catalog/private_catalog_screen.hpp"
#include "support/isolated_settings.hpp"

#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QDir>
#include <QElapsedTimer>
#include <QImage>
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
const QByteArray kGrant = R"({"mode":"synthetic","lease":"fixture-lease"})";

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

void save_shot(QWidget* widget, const QString& filename) {
  const QString root = qEnvironmentVariable("RP_DASHBOARD_TEST_SHOTS");
  if (root.isEmpty()) return;
  const QString path = QDir(root).filePath(filename);
  QDir().mkpath(root);
  widget->resize(720, 420);
  QTest::qWait(30);
  const QPixmap shot = widget->grab();
  if (shot.isNull() || !shot.save(path, "PNG")) {
    check(false, "write " + path.toStdString());
    return;
  }
  std::cout << "screenshot=" << path.toStdString() << " " << shot.width() << "x" << shot.height()
            << "\n";
}

QByteArray fixture_image(const char* format, const QSize& size) {
  QImage image(size, QImage::Format_RGB32);
  image.fill(Qt::blue);
  QBuffer buffer;
  check(buffer.open(QIODevice::WriteOnly) && image.save(&buffer, format),
        std::string("encode ") + format + " preview fixture");
  return buffer.data();
}

void check_previews() {
  using rp::dashboard::private_catalog::show_preview;
  rp::dashboard::ApiResponse reply;
  reply.ok = true;
  QLabel preview;
  const QSize bounds(120, 80);
  auto unavailable = [&] {
    return preview.pixmap().isNull() && preview.text() == QWidget::tr("Preview unavailable");
  };
  reply.raw_body = fixture_image("PNG", {160, 320});
  show_preview(&preview, reply, bounds);
  check(preview.pixmap().size() == QSize(40, 80), "PNG preserves portrait aspect ratio");

  reply.raw_body = fixture_image("JPEG", {640, 320});
  // Pad after the JPEG end marker to exercise the exact response size boundary.
  reply.raw_body.resize(24 * 1024 * 1024, '\0');
  show_preview(&preview, reply, bounds);
  check(preview.pixmap().size() == QSize(120, 60), "24 MiB JPEG preserves landscape aspect ratio");
  reply.raw_body.append('\0');
  show_preview(&preview, reply, bounds);
  check(unavailable(), "oversized response clears the previous image");

  reply.raw_body = fixture_image("BMP", {160, 80});
  show_preview(&preview, reply, bounds);
  check(unavailable(), "unsupported but decodable format is refused");
  reply.raw_body = fixture_image("PNG", {20000, 1});
  show_preview(&preview, reply, bounds);
  check(unavailable(), "excessive source dimension is refused");
  reply.raw_body = QByteArray::fromHex("89504e470d0a1a0a");
  show_preview(&preview, reply, bounds);
  check(unavailable(), "truncated PNG is refused");
  reply.raw_body = fixture_image("PNG", {160, 80});
  reply.ok = false;
  show_preview(&preview, reply, bounds);
  check(unavailable(), "failed requests never render a preview");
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
  check_previews();
  qputenv("RP_CATALOG_SESSION_TOKEN", "fixture-launch");
  qputenv("RP_CATALOG_SESSION_MODE", "synthetic");

  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  const fs::path root = fs::temp_directory_path() / ("rp-dash-catalog-" + std::to_string(stamp));
  fs::create_directories(root);
  const fs::path key = write_key(root);

  {
    rp::dashboard::test::FakeControl origin;
    rp::dashboard::ApiClient api(
        {rp::dashboard::validate_control_url("http://127.0.0.1:" + std::to_string(origin.port())).url,
         {}});
    qputenv("RP_CATALOG_SESSION_ORIGIN", QByteArray::fromStdString(api.base_url().origin));
    origin.reply("POST /private/provenance/unlock", 200, kGrant);
    origin.reply("POST /private/provenance/query", 200, R"({"counts":{},"cards":[],"refs":[]})");
    origin.reply("POST /private/provenance/lock", 200, "{}");
    origin.delay("POST /private/provenance/watch", 30000);
    origin.reply("POST /private/provenance/watch", 200, "{}");
    PrivateCatalogWidget panel;
    panel.set_api(&api);
    panel.apply_local_access(true, key.string());
    panel.show();
    auto* status = panel.findChild<QLabel*>("catalogStatus");
    const bool opened = wait_for(
        [&] {
          return origin.count("POST", "/private/provenance/unlock") >= 1 && status &&
                 status->text().contains(QStringLiteral("Open"));
        },
        2000);
    check(opened, "catalog access on opens the catalog automatically");
    check(status && !status->text().contains(QChar(0xA5)), "status does not contain key material");
    check(!panel.findChild<QPushButton*>("catalogRelock") && !panel.findChild<QPushButton*>("catalogUnlock"),
          "the toolbar has no lock or unlock action");
    save_shot(&panel, QStringLiteral("references-open.png"));
    // Switching away and back must leave the open catalog alone.
    panel.hide();
    panel.show();
    QTest::qWait(150);
    check(origin.count("POST", "/private/provenance/lock") == 0 &&
              origin.count("POST", "/private/provenance/unlock") == 1 &&
              status->text().contains(QStringLiteral("Open")),
          "hiding and showing References keeps the catalog open");
  }
  {
    rp::dashboard::test::FakeControl origin;
    rp::dashboard::ApiClient api(
        {rp::dashboard::validate_control_url("http://127.0.0.1:" + std::to_string(origin.port())).url,
         {}});
    qputenv("RP_CATALOG_SESSION_ORIGIN", QByteArray::fromStdString(api.base_url().origin));
    origin.reply("POST /private/provenance/unlock", 200, kGrant);
    PrivateCatalogWidget panel;
    panel.set_api(&api);
    panel.apply_local_access(false, key.string());
    panel.show();
    QTest::qWait(200);
    check(origin.count("POST", "/private/provenance/unlock") == 0, "access off does not open the catalog");
    auto* status = panel.findChild<QLabel*>("catalogStatus");
    check(status && status->text().contains(QStringLiteral("disabled")), "access off stays closed");
    check(!panel.findChild<QPushButton*>("catalogUnlock"), "access off shows no Unlock action");
    panel.consider_auto_unlock();
    QTest::qWait(100);
    check(origin.count("POST", "/private/provenance/unlock") == 0, "re-showing does nothing without access");
    save_shot(&panel, QStringLiteral("references-disabled.png"));
  }

  fs::remove_all(root);
  if (g_failures != 0) {
    std::cerr << g_failures << " failure(s)\n";
    return 1;
  }
  std::cout << "catalog_access_gui_test ok\n";
  return 0;
}
