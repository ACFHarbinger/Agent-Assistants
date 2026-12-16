#include <QApplication>
#include <QFile>
#include <QPointer>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTreeWidget>
#include <QWindow>

#include "app/main_window.hpp"
#include "net/api_client.hpp"
#include "screens/extract/extract_screen.hpp"
#include "support/isolated_settings.hpp"
#include "support/no_live_control.hpp"

namespace {

// One second of red YUV420 video. The desktop check can exercise libmpv without
// a codec encoder, network access or a media file from the user's data directory.
bool write_red_clip(const QString& path) {
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly)) return false;
  QByteArray clip("YUV4MPEG2 W16 H16 F25:1 Ip A1:1 C420jpeg\n");
  const QByteArray frame = "FRAME\n" + QByteArray(256, 81) + QByteArray(64, 90) + QByteArray(64, 240);
  for (int i = 0; i < 25; ++i) clip += frame;
  return file.write(clip) == clip.size() && file.flush();
}

bool shows_red_frame(rp::dashboard::extract::MpvWidget* surface) {
  const QImage frame = surface->grab_current_frame();
  if (frame.isNull()) return false;
  const QColor center = frame.pixelColor(frame.rect().center());
  return center.red() > 160 && center.green() < 80 && center.blue() < 80;
}

}  // namespace

class ExtractNavigationTest : public QObject {
  Q_OBJECT

 private slots:
  void open_from_sidebar() {
    rp::dashboard::test::IsolatedSettings isolated_settings;
    QTemporaryDir root;
    QVERIFY(root.isValid());
    qputenv("ROGUE_PLAY_DATA", root.path().toUtf8());
    const auto dir = root.path().toStdString();
    rp::dashboard::MainWindow window(nullptr, nullptr, nullptr, dir, dir,
                                     rp::dashboard::NavigationRequest{"overview", {}});
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QVERIFY(!window.findChild<rp::dashboard::extract::MpvWidget*>());
    const QPointer<QWindow> original = window.windowHandle();
    const WId original_id = window.winId();
    QSignalSpy visibility(original, &QWindow::visibleChanged);

    window.set_nav_filter("Extract");
    auto* nav = window.findChild<QTreeWidget*>();
    QVERIFY(nav);
    auto items = nav->findItems("Extract", Qt::MatchExactly | Qt::MatchRecursive);
    QCOMPARE(items.size(), 1);
    nav->scrollToItem(items.first());
    QTest::mouseClick(nav->viewport(), Qt::LeftButton, Qt::NoModifier,
                      nav->visualItemRect(items.first()).center());
    QCOMPARE(window.active_screen_id(), "extract");
    auto* screen = dynamic_cast<rp::dashboard::ExtractScreen*>(window.active_screen());
    QVERIFY(screen && screen->widget()->isVisible());
    QCOMPARE(window.windowHandle(), original.data());
    QCOMPARE(window.winId(), original_id);
    for (QWidget* top_level : QApplication::topLevelWidgets()) {
      if (top_level->isVisible()) QCOMPARE(top_level, &window);
    }
    QVERIFY(visibility.isEmpty());

    const QString video = root.filePath("red clip.y4m");
    QVERIFY(write_red_clip(video));
    window.activate_from_external(video, {});
    QCOMPARE(screen->player()->active_video_path(), video);
    // The offscreen platform tests navigation. On a desktop also verify the
    // decoded frame reaches the embedded player, including after a revisit.
    const bool desktop = QApplication::platformName() != "offscreen";
    if (desktop) QTRY_VERIFY(shows_red_frame(screen->player()->mpv_widget()));
    QVERIFY(window.navigate_to("overview"));
    QVERIFY(window.navigate_back());
    QCOMPARE(window.active_screen(), screen);
    QCOMPARE(screen->player()->active_video_path(), video);
    if (desktop) QTRY_VERIFY(shows_red_frame(screen->player()->mpv_widget()));
    QCOMPARE(window.winId(), original_id);
    QVERIFY(visibility.isEmpty());

    // The window has no client, so its screens made their own: none may aim at a live
    // server (support/no_live_control.hpp).
    const auto clients = window.findChildren<rp::dashboard::ApiClient*>();
    QVERIFY(!clients.isEmpty());
    for (const auto* client : clients) {
      QCOMPARE(client->base_url().port, rp::dashboard::test::closed_control_port());
    }
  }
};

QTEST_MAIN(ExtractNavigationTest)
#include "extract_navigation_test.moc"
