// Offscreen GUI smoke for the hands-on time log (#653).

#include <QApplication>
#include <iostream>

#include "screens/time_log/register.hpp"
#include "screens/time_log/time_log_screen.hpp"
#include "support/isolated_settings.hpp"

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);

  auto screen = rp::dashboard::time_log::create_time_log_screen();
  int failures = 0;
  auto check = [&](bool cond, const char* msg) {
    if (!cond) {
      std::cerr << "GUI SMOKE FAIL: " << msg << "\n";
      ++failures;
    }
  };
  check(screen->descriptor().id == "time-log", "descriptor id");
  check(screen->widget() != nullptr, "widget exists");

  auto* widget = static_cast<rp::dashboard::time_log::TimeLogWidget*>(screen->widget());
  rp::dashboard::time_log::TimeLogReport empty;
  empty.day.date = "2026-12-30";
  empty.day.recorded = false;
  widget->date_edit()->setText(QStringLiteral("2026-12-30"));
  widget->set_report(empty);
  check(widget->hand_edit()->text().isEmpty(), "empty day leaves hand blank");
  check(widget->delegated_edit()->text().isEmpty(), "empty day leaves delegated blank");
  check(widget->days_table()->rowCount() == 0, "empty log lists no days");
  check(widget->status_label()->text().contains(QStringLiteral("Empty day")),
        "empty day status");

  rp::dashboard::time_log::TimeLogReport recorded;
  recorded.day.date = "2026-12-30";
  recorded.day.recorded = true;
  recorded.day.hand_minutes = 90;
  recorded.day.delegated_minutes = 40;
  recorded.day.note = "sketches";
  recorded.days.push_back(recorded.day);
  recorded.recorded_days = 1;
  recorded.hand_minutes = 90;
  recorded.delegated_minutes = 40;
  widget->set_report(recorded);
  check(widget->hand_edit()->text() == QStringLiteral("90"), "recorded hand shown");
  check(widget->delegated_edit()->text() == QStringLiteral("40"), "recorded delegated shown");
  check(widget->days_table()->rowCount() == 1, "recorded day listed");

  if (failures == 0) std::cout << "time_log_gui_smoke_test OK\n";
  return failures == 0 ? 0 : 1;
}
