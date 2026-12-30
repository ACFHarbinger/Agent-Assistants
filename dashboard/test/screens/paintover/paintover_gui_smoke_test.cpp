#include <QApplication>
#include <QFile>
#include <QImage>
#include <QTemporaryDir>

#include <iostream>

#include "screens/paintover/paintover_canvas.hpp"
#include "screens/paintover/paintover_screen.hpp"
#include "screens/paintover/register.hpp"
#include "support/isolated_settings.hpp"

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);

  auto screen = rp::dashboard::paintover::create_paintover_screen();
  int failures = 0;
  auto check = [&](bool cond, const char* msg) {
    if (!cond) {
      std::cerr << "GUI SMOKE FAIL: " << msg << "\n";
      ++failures;
    }
  };
  check(screen->descriptor().id == "paintover", "descriptor id");
  auto* widget = dynamic_cast<rp::dashboard::paintover::PaintoverWidget*>(screen->widget());
  check(widget != nullptr, "widget exists");
  if (!widget) return 1;

  QTemporaryDir tmp;
  check(tmp.isValid(), "temp dir");
  const QString still_path = tmp.filePath("still.png");
  QImage still(16, 12, QImage::Format_ARGB32);
  still.fill(qRgb(40, 40, 40));
  check(still.save(still_path), "write still");
  QByteArray still_bytes;
  {
    QFile file(still_path);
    check(file.open(QFile::ReadOnly), "read still after write");
    still_bytes = file.readAll();
  }

  widget->open_still_image(still, still_path);
  widget->canvas()->begin_stroke_at(2, 2);
  widget->canvas()->paint_at(6, 5);
  check(widget->doc().layers.size() == 1, "opened still has a layer");
  check(!widget->doc().layers[0].strokes.empty(), "hand-painted a stroke");
  check(rp::dashboard::paintover::painted_pixels(widget->doc()) > 0, "hand-painted pixels");
  check(widget->findChild<QWidget*>("paintoverCanvas") != nullptr, "canvas exists");
  check(widget->auto_fix_button() != nullptr, "auto-fix button exists");

  const QString path = tmp.filePath("hand.json");
  QString error;
  check(widget->save_to(path, &error), "save hand-painted layers");
  widget->canvas()->begin_stroke_at(1, 1);
  check(widget->doc().layers[0].strokes.size() == 2, "extra stroke before reload");
  check(widget->load_from(path, &error), "reload saved layers");
  check(widget->doc().layers[0].strokes.size() == 1, "reload restores hand layers");
  const auto before = widget->doc().layers[0].strokes.size();
  widget->measure_text();
  check(widget->doc().layers[0].strokes.size() == before, "measure leaves layers unchanged");

  QString refuse;
  check(!widget->request_auto_fix(&refuse), "auto-fix request is refused");
  check(refuse.contains(QStringLiteral("refused auto-fix")), "auto-fix refusal is explicit");

  QFile still_file(still_path);
  check(still_file.open(QFile::ReadOnly), "reread still");
  check(still_file.readAll() == still_bytes, "still was not rewritten");

  if (failures == 0) std::cout << "paintover_gui_smoke_test OK\n";
  return failures == 0 ? 0 : 1;
}
