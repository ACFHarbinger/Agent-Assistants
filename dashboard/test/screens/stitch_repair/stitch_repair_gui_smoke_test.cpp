#include <QApplication>
#include <QDir>
#include <QImage>
#include <QTemporaryDir>

#include <iostream>

#include "screens/stitch_repair/register.hpp"
#include "screens/stitch_repair/stitch_repair_canvas.hpp"
#include "screens/stitch_repair/stitch_repair_screen.hpp"
#include "support/isolated_settings.hpp"

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);

  auto screen = rp::dashboard::stitch_repair::create_stitch_repair_screen();
  int failures = 0;
  auto check = [&](bool cond, const char* msg) {
    if (!cond) {
      std::cerr << "GUI SMOKE FAIL: " << msg << "\n";
      ++failures;
    }
  };
  check(screen->descriptor().id == "stitch-repair", "descriptor id");
  auto* widget = dynamic_cast<rp::dashboard::stitch_repair::StitchRepairWidget*>(screen->widget());
  check(widget != nullptr, "widget exists");
  if (!widget) return 1;

  QImage original(16, 12, QImage::Format_ARGB32);
  QImage repair(16, 12, QImage::Format_ARGB32);
  original.fill(qRgb(40, 40, 40));
  repair.fill(qRgb(80, 20, 20));
  widget->load_pair_images(original, repair);
  widget->canvas()->place_seam_point(2, 2);
  widget->canvas()->place_seam_point(10, 8);
  widget->canvas()->set_tool(rp::dashboard::stitch_repair::StitchRepairCanvas::Tool::Mask);
  widget->canvas()->paint_mask_at(5, 5);

  check(widget->doc().seam.size() == 2, "hand-placed two seam points");
  check(rp::dashboard::stitch_repair::mask_pixels(widget->doc()) > 0, "hand-painted mask");
  check(widget->findChild<QWidget*>("stitchRepairLoupe") != nullptr, "loupe exists");
  check(widget->findChild<QWidget*>("stitchRepairCanvas") != nullptr, "canvas exists");

  QTemporaryDir tmp;
  check(tmp.isValid(), "temp dir");
  const QString path = tmp.filePath("hand.json");
  QString error;
  check(widget->save_to(path, &error), "save hand placement");
  widget->canvas()->place_seam_point(1, 1);
  check(widget->doc().seam.size() == 3, "extra point before reload");
  check(widget->load_from(path, &error), "reload saved placement");
  check(widget->doc().seam.size() == 2, "reload restores hand seam");
  const auto before = widget->doc().seam.size();
  widget->measure_text();
  check(widget->doc().seam.size() == before, "measure leaves the seam unchanged");

  if (failures == 0) std::cout << "stitch_repair_gui_smoke_test OK\n";
  return failures == 0 ? 0 : 1;
}
