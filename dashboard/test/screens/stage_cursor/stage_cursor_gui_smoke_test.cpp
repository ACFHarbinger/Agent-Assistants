// Offscreen GUI smoke for the Stage Cursor screen (#556).

#include <QApplication>
#include <QString>
#include <iostream>

#include "screens/stage_cursor/register.hpp"
#include "screens/stage_cursor/stage_cursor_screen.hpp"
#include "support/isolated_settings.hpp"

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
    const QString marks = widget->left_view()->status_text();
    check(marks.contains(QStringLiteral("cached")), "cached mark visible");
    check(marks.contains(QStringLiteral("unsampled")), "unsampled mark visible");
    widget->move_cursor(140.0);
    check(widget->left_view()->status_text().contains(QStringLiteral("140.0")),
          "left view cursor");
    check(widget->right_view()->status_text().contains(QStringLiteral("140.0")),
          "right view cursor");
  }
  if (failures == 0) std::cout << "stage_cursor_gui_smoke_test OK\n";
  return failures == 0 ? 0 : 1;
}
