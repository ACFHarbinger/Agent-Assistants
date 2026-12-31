// Offscreen GUI smoke for the Stage Cursor screen (#556).

#include <QApplication>
#include <QBuffer>
#include <QColor>
#include <QImage>
#include <QString>
#include <iostream>

#include "screens/stage_cursor/register.hpp"
#include "screens/stage_cursor/stage_cursor_screen.hpp"
#include "support/isolated_settings.hpp"

namespace {

QByteArray png_bytes(QColor color) {
  QImage image(32, 32, QImage::Format_ARGB32);
  image.fill(color);
  QByteArray bytes;
  QBuffer buffer(&bytes);
  buffer.open(QIODevice::WriteOnly);
  image.save(&buffer, "PNG");
  return bytes;
}

}  // namespace

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);

  auto screen = rp::dashboard::stage_cursor::create_stage_cursor_screen();
  int failures = 0;
  auto check = [&](bool cond, const char* msg) {
    if (!cond) {
      std::cerr << "GUI SMOKE FAIL: " << msg << "\n";
      ++failures;
    }
  };
  check(screen->descriptor().id == "stage-cursor", "descriptor id");
  check(screen->widget() != nullptr, "widget exists");

  auto* typed = dynamic_cast<rp::dashboard::stage_cursor::StageCursorScreen*>(screen.get());
  check(typed != nullptr, "screen type");
  if (typed) {
    auto* widget = typed->stage_widget();
    check(widget->left_view()->view_mode() == "overlay", "demo overlay after alignment");
    check(widget->left_view()->overlay_drawn(), "decoded overlay drawn on demo");
    const QString marks = widget->left_view()->status_text();
    check(marks.contains(QStringLiteral("cached")), "cached mark visible");
    check(marks.contains(QStringLiteral("unsampled")), "unsampled mark visible");
    widget->move_cursor(140.0);
    check(widget->left_view()->status_text().contains(QStringLiteral("140.0")),
          "left view cursor");
    check(widget->right_view()->status_text().contains(QStringLiteral("140.0")),
          "right view cursor");

    const std::string live = R"({
      "schema": "rp-stage-manifest@1",
      "run_id": "live_run",
      "pipeline": "generation",
      "samples": [{"t_ms": 0}, {"t_ms": 100}, {"t_ms": 200}],
      "stages": [
        {"stage_id": "cached-node", "cached": true, "preview": "stages/a.png",
         "coords": {"width": 256, "height": 256, "crop_x": 100, "crop_y": 40,
           "crop_w": 80, "crop_h": 80, "scale": 0.5, "pad_left": 3, "pad_top": 1,
           "pad_right": 7, "pad_bottom": 5}},
        {"stage_id": "short-node", "preview": "stages/b.png", "start_ms": 120, "end_ms": 160,
         "coords": {"width": 256, "height": 256, "crop_x": 100, "crop_y": 40,
           "crop_w": 80, "crop_h": 80, "scale": 0.5, "pad_left": 3, "pad_top": 1,
           "pad_right": 7, "pad_bottom": 5}}
      ]
    })";
    check(widget->load_manifest_json(live), "live manifest json loads");
    widget->set_stage_image_bytes(0, png_bytes(QColor(20, 80, 160)));
    widget->set_stage_image_bytes(1, png_bytes(QColor(160, 80, 20)));
    check(widget->run_id() == "live_run", "live run id");
    check(widget->left_view()->view_mode() == "overlay", "live overlay after alignment");
    check(widget->left_view()->overlay_drawn(), "decoded overlay drawn on live run");
    check(widget->left_view()->status_text().contains(QStringLiteral("cached")),
          "live cached mark");
    check(widget->left_view()->status_text().contains(QStringLiteral("unsampled")),
          "live unsampled mark");

    const std::string failed = R"({
      "schema": "rp-stage-manifest@1",
      "run_id": "live_run",
      "pipeline": "stitch",
      "samples": [{"t_ms": 0}, {"t_ms": 100}],
      "stages": [
        {"stage_id": "a", "preview": "stages/a.png",
         "coords": {"width": 256, "height": 256, "scale": 1.0}},
        {"stage_id": "b", "preview": "stages/b.png",
         "coords": {"width": 10, "height": 10, "has_transform": false}}
      ]
    })";
    check(widget->load_manifest_json(failed), "failed-alignment manifest loads");
    widget->set_stage_image_bytes(0, png_bytes(QColor(20, 80, 160)));
    widget->set_stage_image_bytes(1, png_bytes(QColor(160, 80, 20)));
    check(widget->left_view()->view_mode() == "separate", "two views when alignment fails");
    check(!widget->left_view()->overlay_drawn(), "overlay refuses to draw when alignment fails");

    rp::dashboard::stage_cursor::StageCursorWidget other;
    check(other.load_manifest_json(live), "second widget loads the same run");
    widget->load_manifest_json(live);
    widget->move_cursor(175.0);
    other.sync_from_store();
    check(other.cursor_ms() == 175.0, "shared cursor reaches the other open view");
  }
  if (failures == 0) std::cout << "stage_cursor_gui_smoke_test OK\n";
  return failures == 0 ? 0 : 1;
}
