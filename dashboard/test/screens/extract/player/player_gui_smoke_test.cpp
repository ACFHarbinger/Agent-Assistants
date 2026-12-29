// Offscreen Qt 6 GUI smoke test for ExtractPlayerWidget (#217).
// Run with QT_QPA_PLATFORM=offscreen once qt6-base-dev is installed.

#include <QApplication>
#include <QImage>
#include <QMouseEvent>
#include <QOpenGLWidget>

#include <cassert>
#include <cstdlib>
#include <iostream>
#include "support/isolated_settings.hpp"

#include "screens/extract/player/extract_player_widget.hpp"
#include "screens/extract/player/scrub_bar_widget.hpp"

using namespace rp::dashboard::extract;

namespace {

void expect(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    std::exit(1);
  }
}

}  // namespace

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);

  ExtractPlayerWidget player;
  player.resize(1024, 680);
  player.show();
  app.processEvents();
  expect(qobject_cast<QOpenGLWidget*>(player.mpv_widget()) == nullptr,
         "offscreen player is not a QOpenGLWidget");

  // Open two tabs and verify tab switching & last-tab refusal.
  player.open_video("/tmp/smoke_video_a.mkv", true);
  expect(player.video_tabs()->count() == 1, "1 tab after first open");

  QString last_status;
  QObject::connect(&player, &ExtractPlayerWidget::status_message,
                   [&](const QString& m) { last_status = m; });
  player.close_tab(0);
  expect(player.video_tabs()->count() == 1, "refused closing last tab");
  expect(last_status == "Cannot close the last active video.", "exact refusal message");

  player.open_video("/tmp/smoke_video_b.mkv", true);
  expect(player.video_tabs()->count() == 2, "2 tabs open");

  // Range + cuts + tags + playback loop. Loop A/B must show set times the same
  // way Start/End do, and must not be a bare "A"/"B" next to extraction range.
  player.seek_to_ms(1000, true);
  player.set_range_start_here();
  player.set_ab_a_here();
  player.seek_to_ms(4000, true);
  player.set_range_end_here();
  player.set_ab_b_here();
  expect(player.session().has_valid_range(), "valid range set");
  expect(player.range_start_button_text().startsWith("Start ["), "extraction Start shows time");
  expect(player.range_end_button_text().startsWith("End ["), "extraction End shows time");
  expect(player.ab_a_button_text().startsWith("Loop A ["), "playback loop A shows time");
  expect(player.ab_b_button_text().startsWith("Loop B ["), "playback loop B shows time");
  expect(player.ab_a_button_text() != QStringLiteral("A"), "loop A is not a bare A");
  expect(player.session().active()->ab_loop.is_active(), "playback loop active after A and B");
  player.add_cut_from_range();
  expect(player.session().active()->cuts.size() == 1, "cut added from range");
  player.add_tag_here("Key Pose");
  expect(player.session().active()->tags.size() == 1, "tag added");

  const QString json = player.save_session_json();
  ExtractPlayerWidget player2;
  expect(player2.restore_session_json(json), "restore_session_json succeeded");
  player2.show();
  app.processEvents();
  expect(player2.video_tabs()->count() == 2, "restored 2 tabs");

  // A nearby late hover still must not paint once the hover time has moved.
  {
    ScrubBarWidget bar;
    bar.resize(480, 34);
    bar.set_duration_ms(10000);
    bar.show();
    app.processEvents();

    auto hover_at = [&](int x) {
      const QPointF pos(x, 16);
      QMouseEvent move(QEvent::MouseMove, pos, bar.mapToGlobal(pos.toPoint()), Qt::NoButton,
                       Qt::NoButton, Qt::NoModifier);
      QApplication::sendEvent(&bar, &move);
      app.processEvents();
    };
    hover_at(102);  // ~2000 ms on a 480 px bar
    const int64_t first_hover = bar.hover_ms();
    expect(first_hover >= 0, "scrub hover records a time");

    QImage first(32, 18, QImage::Format_RGB32);
    first.fill(qRgb(220, 20, 20));
    bar.set_hover_thumbnail(first_hover, first);
    expect(bar.hover_thumbnail_shown(), "matching hover still paints");
    const QImage painted_first = bar.hover_thumbnail_image();
    const QRgb first_px = painted_first.isNull()
                              ? 0
                              : painted_first.pixel(painted_first.width() / 2, painted_first.height() / 2);
    expect(!painted_first.isNull() && qRed(first_px) > 180 && qBlue(first_px) < 80,
           "matching hover still keeps the requested frame");

    hover_at(111);  // ~2200 ms, within the old 1500 ms window
    const int64_t second_hover = bar.hover_ms();
    expect(second_hover != first_hover, "hover time moved");

    QImage late(32, 18, QImage::Format_RGB32);
    late.fill(qRgb(20, 20, 220));
    bar.set_hover_thumbnail(first_hover, late);
    const QImage after_late = bar.hover_thumbnail_image();
    const QRgb late_px = after_late.isNull()
                             ? 0
                             : after_late.pixel(after_late.width() / 2, after_late.height() / 2);
    expect(!after_late.isNull() && qRed(late_px) > 180 && qBlue(late_px) < 80,
           "nearby late hover still must not replace the current hover frame");

    QImage current(32, 18, QImage::Format_RGB32);
    current.fill(qRgb(20, 180, 20));
    bar.set_hover_thumbnail(second_hover, current);
    const QImage painted_current = bar.hover_thumbnail_image();
    const QRgb current_px =
        painted_current.isNull()
            ? 0
            : painted_current.pixel(painted_current.width() / 2, painted_current.height() / 2);
    expect(!painted_current.isNull() && qGreen(current_px) > 140 && qRed(current_px) < 80,
           "still for the current hover time paints");
  }

  std::cout << "extract_player_gui_smoke: ALL PASS\n";
  return 0;
}
