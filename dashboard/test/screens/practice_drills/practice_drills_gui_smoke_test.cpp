// Offscreen GUI smoke for the practice drills screen (#650).

#include <QApplication>
#include <iostream>

#include "screens/practice_drills/practice_drills_screen.hpp"
#include "screens/practice_drills/register.hpp"
#include "support/isolated_settings.hpp"

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);

  auto screen = rp::dashboard::practice_drills::create_practice_drills_screen();
  int failures = 0;
  auto check = [&](bool cond, const char* msg) {
    if (!cond) {
      std::cerr << "GUI SMOKE FAIL: " << msg << "\n";
      ++failures;
    }
  };
  check(screen->descriptor().id == "practice-drills", "descriptor id");
  check(screen->widget() != nullptr, "widget exists");

  auto* widget = dynamic_cast<rp::dashboard::practice_drills::PracticeDrillsWidget*>(screen->widget());
  check(widget != nullptr, "practice drills widget");
  if (widget) {
    check(widget->attempt_edit() != nullptr, "attempt editor exists");
    check(widget->attempt_edit()->toPlainText().isEmpty(), "attempt starts empty");
    widget->attempt_edit()->setPlainText(QStringLiteral("A B D E"));
    rp::dashboard::practice_drills::CheckResult rejected;
    rejected.ok = false;
    rejected.rewritten = false;
    rejected.attempt = "A B D E";
    rejected.verdict = "rejected";
    rejected.detail = "walk is feasible but not shortest";
    widget->apply_check_result(rejected);
    check(widget->attempt_edit()->toPlainText() == QStringLiteral("A B D E"),
          "wrong attempt is not rewritten");
    check(widget->result_label()->text().contains(QStringLiteral("rejected")), "shows rejection");
  }
  if (failures == 0) std::cout << "practice_drills_gui_smoke_test OK\n";
  return failures == 0 ? 0 : 1;
}
