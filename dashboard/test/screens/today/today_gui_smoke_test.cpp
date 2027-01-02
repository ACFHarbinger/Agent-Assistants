#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QTableWidget>
#include <QTest>

#include <iostream>

#include "screens/today/today_screen.hpp"
#include "support/isolated_settings.hpp"

using namespace rp::dashboard::today;

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);

  TodayWidget widget;
  widget.resize(1100, 800);
  widget.show();
  QTest::qWait(10);

  int checks = 0;
  int failures = 0;
  auto check = [&](bool cond, const char* msg) {
    ++checks;
    if (!cond) {
      std::cerr << "FAIL: " << msg << "\n";
      ++failures;
    }
  };

  check(widget.day_label() != nullptr, "day label exists");
  check(widget.inbox_edit() != nullptr, "inbox edit exists");
  check(widget.habit_box("sleep") == nullptr, "habits empty before load");
  check(widget.week_table() != nullptr, "week table exists");
  check(widget.hours_table() != nullptr, "hours table exists");

  TodayState state;
  state.day = "2026-12-30";
  state.timezone = "Europe/Lisbon";
  state.day_start = "04:00";
  state.habits = {
      {"sleep", "Sleep", false, "2026-12-30", ""},
      {"walk", "Walk", true, "2026-12-30", "done"},
      {"outside", "Time outside", false, "2026-12-30", ""},
      {"exercise", "Exercise", false, "2026-12-30", ""},
  };
  state.week.start = "2026-12-28";
  state.week.end = "2027-01-03";
  state.week.days = {
      {"2026-12-28", {}},
      {"2026-12-29", {}},
      {"2026-12-30", {{"walk", "Walk", true, "2026-12-30", "done"}}},
      {"2026-12-31", {}},
      {"2027-01-01", {}},
      {"2027-01-02", {}},
      {"2027-01-03", {}},
  };
  state.hours.start = "2026-12-27";
  state.hours.end = "2027-01-02";
  HoursDayRow empty_sun;
  empty_sun.date = "2026-12-27";
  HoursDayRow empty_mon;
  empty_mon.date = "2026-12-28";
  HoursDayRow empty_tue;
  empty_tue.date = "2026-12-29";
  HoursDayRow recorded_wed;
  recorded_wed.date = "2026-12-30";
  recorded_wed.recorded = true;
  recorded_wed.hand_minutes = 90;
  recorded_wed.delegated_minutes = 40;
  HoursDayRow empty_thu;
  empty_thu.date = "2026-12-31";
  HoursDayRow empty_fri;
  empty_fri.date = "2027-01-01";
  HoursDayRow empty_sat;
  empty_sat.date = "2027-01-02";
  state.hours.days = {empty_sun, empty_mon, empty_tue, recorded_wed, empty_thu, empty_fri, empty_sat};
  state.hours.recorded_days = 1;
  state.hours.hand_minutes = 90;
  state.hours.delegated_minutes = 40;
  state.inbox = {{"t1", "Buy milk", "todo", "task"}};
  state.tasks = {{"t2", "Ship notes", "todo", "task"}};
  CardRow regular;
  regular.id = "c1";
  regular.title = "Attention";
  regular.front = "What is attention?";
  regular.back = "A filter.";
  regular.drill = false;
  CardRow drill;
  drill.id = "c2";
  drill.title = "Lean drills";
  drill.front = "Prove A /\\ B.";
  drill.back = "Intro.";
  drill.anchor_slug = "and-intro";
  drill.drill = true;
  state.cards = {regular, drill};

  widget.apply_today(state);
  check(widget.day_label()->text().contains("Europe/Lisbon"), "shows Lisbon timezone");
  check(widget.day_label()->text().contains("04:00"), "shows 04:00 day start");
  check(widget.habit_box("sleep") != nullptr, "sleep habit checkbox");
  check(widget.habit_box("walk") != nullptr, "walk habit checkbox");
  check(widget.habit_box("outside") != nullptr, "outside habit checkbox");
  check(widget.habit_box("exercise") != nullptr, "exercise habit checkbox");
  check(widget.week_label()->text().contains("2026-12-28"), "week start shown");
  check(widget.week_table()->columnCount() == 7, "week has seven days");
  check(widget.week_table()->rowCount() == 4, "week has four habits");
  check(widget.week_table()->item(1, 0) != nullptr && widget.week_table()->item(1, 0)->text().isEmpty(),
        "empty Monday walk cell stays empty");
  check(widget.week_table()->item(1, 2) != nullptr && widget.week_table()->item(1, 2)->text() == QString("done"),
        "Wednesday walk is done");
  check(widget.hours_label()->text().contains("2026-12-27"), "hours week start shown");
  check(widget.hours_table()->columnCount() == 7, "hours week has seven days");
  check(widget.hours_table()->rowCount() == 2, "hours week has hand and delegated rows");
  check(widget.hours_table()->item(0, 0) != nullptr && widget.hours_table()->item(0, 0)->text().isEmpty(),
        "empty Sunday hand cell stays empty");
  check(widget.hours_table()->item(1, 0) != nullptr && widget.hours_table()->item(1, 0)->text().isEmpty(),
        "empty Sunday delegated cell stays empty");
  check(widget.hours_table()->item(0, 3) != nullptr && widget.hours_table()->item(0, 3)->text() == QString("90"),
        "Wednesday hand minutes shown");
  check(widget.hours_table()->item(1, 3) != nullptr && widget.hours_table()->item(1, 3)->text() == QString("40"),
        "Wednesday delegated minutes shown");
  check(widget.hours_table()->editTriggers() == QAbstractItemView::NoEditTriggers,
        "hours table stays read-only");
  check(widget.inbox_list()->count() == 1, "inbox lists captured task");
  check(widget.task_list()->count() == 1, "work tasks listed");
  check(widget.card_list()->count() == 2, "due cards listed");
  check(widget.card_front()->text() == QString("Front hidden"), "front hidden until asked");

  widget.reveal_card_front();
  check(widget.card_front()->text() == QString("What is attention?"), "front shown after ask");

  widget.capture_inbox_local("Call bank");
  check(widget.inbox_list()->count() == 2, "local inbox capture");

  widget.set_habit_local("sleep", true);
  check(widget.state().habits[0].done, "local habit check-in");

  auto* fail = widget.findChild<QPushButton*>("todayDrillFail");
  check(fail != nullptr, "solver fail button exists");

  std::cout << "today_gui_smoke_test: " << (checks - failures) << "/" << checks << " passed\n";
  return failures == 0 ? 0 : 1;
}
