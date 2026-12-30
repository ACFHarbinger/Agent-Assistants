// Offscreen GUI smoke for the daily sketch (#655).

#include <QApplication>
#include <iostream>

#include "support/isolated_settings.hpp"
#include "screens/daily_sketch/daily_sketch_screen.hpp"
#include "screens/daily_sketch/register.hpp"

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);

  auto screen = rp::dashboard::daily_sketch::create_daily_sketch_screen();
  int failures = 0;
  auto check = [&](bool cond, const char* msg) {
    if (!cond) {
      std::cerr << "GUI SMOKE FAIL: " << msg << "\n";
      ++failures;
    }
  };
  check(screen->descriptor().id == "daily_sketch", "descriptor id");
  check(screen->widget() != nullptr, "widget exists");

  rp::dashboard::daily_sketch::DailySketchWidget widget;
  check(widget.prompt_label() != nullptr, "prompt label");
  check(widget.timer_label() != nullptr, "timer label");
  check(widget.gallery_list() != nullptr, "gallery list");
  check(widget.canvas() != nullptr, "canvas");
  check(widget.save_button() != nullptr, "save button");

  rp::dashboard::daily_sketch::Store empty;
  empty.notice = "One timed prompt per day.";
  empty.today = "2026-12-30";
  empty.timer_seconds = 600;
  empty.day.date = "2026-12-30";
  empty.day.prompt = "a cup on a wooden table";
  empty.day.timer_seconds = 600;
  empty.day.saved = false;
  widget.set_store(empty);
  check(widget.prompt_label()->text().contains(QStringLiteral("a cup on a wooden table")),
        "today's prompt is shown");
  check(widget.timer_label()->text().contains(QStringLiteral("10:00")), "timer is shown");
  check(widget.gallery_list()->count() == 0, "empty day leaves gallery empty");
  check(!widget.canvas()->has_ink(), "canvas starts blank");

  widget.start_timer();
  widget.tick_timer();
  check(widget.timer_label()->text().contains(QStringLiteral("09:59")), "timer counts down");

  rp::dashboard::daily_sketch::Store saved;
  saved.day.date = "2026-12-30";
  saved.day.prompt = "a cup on a wooden table";
  saved.day.timer_seconds = 600;
  saved.day.saved = true;
  saved.gallery.push_back({"2026-12-29", "a hand holding a pencil",
                           "2026-12-29T12:00:00Z", "cross", 80});
  widget.set_store(saved);
  check(widget.gallery_list()->count() == 1, "gallery shows only the saved drawing");
  check(widget.gallery_list()->item(0)->text().contains(QStringLiteral("2026-12-29")),
        "saved date listed");

  if (failures == 0) std::cout << "daily_sketch_gui_smoke_test OK\n";
  return failures == 0 ? 0 : 1;
}
