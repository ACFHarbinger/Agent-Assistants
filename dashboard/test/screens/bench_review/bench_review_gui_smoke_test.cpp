#include <QApplication>
#include <iostream>

#include "support/isolated_settings.hpp"
#include "screens/bench_review/register.hpp"
#include "screens/bench_review/bench_review_screen.hpp"

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);

  auto screen = rp::dashboard::bench_review::create_bench_review_screen();
  int failures = 0;
  auto check = [&](bool cond, const char* msg) {
    if (!cond) {
      std::cerr << "GUI SMOKE FAIL: " << msg << "\n";
      ++failures;
    }
  };
  check(screen != nullptr, "create");
  check(screen->descriptor().id == "bench-review", "descriptor id");
  check(screen->widget() != nullptr, "widget exists");

  auto* widget = static_cast<rp::dashboard::bench_review::BenchReviewWidget*>(screen->widget());
  rp::dashboard::bench_review::RunList list;
  list.root = "/tmp/runs";
  list.metrics = {"composite_score", "dino_cos"};
  rp::dashboard::bench_review::RunRow row;
  row.name = "child_run";
  row.n_sheets = 1;
  row.dev.values.emplace_back("composite_score", 0.74);
  row.eval.values.emplace_back("composite_score", 0.65);
  list.runs.push_back(row);
  widget->set_runs(list);
  check(widget->runs().runs.size() == 1, "model round-trip");
  check(widget->selected_metric() == "composite_score" || widget->selected_metric() == "dino_cos",
        "metric combo");

  rp::dashboard::bench_review::TrendSeries trends;
  trends.metric = "composite_score";
  trends.dev.push_back({"a", 1, 0.70});
  trends.dev.push_back({"b", 2, 0.74});
  widget->set_trends(trends);
  check(widget->trends().dev.size() == 2, "trends applied");

  // --- Bug-Spotting Drill GUI & HITL tests ---
  screen->on_activated({"bench-review", {{"tab", "bug-spot"}}});
  check(widget->mode() == rp::dashboard::bench_review::BenchReviewWidget::Mode::BugSpot,
        "route opens bug-spot mode");
  check(widget->drill_count() == 4, "builtin drills loaded");

  widget->resize(1280, 800);
  widget->show();
  QApplication::processEvents();

  // HARD HITL RULE: never pre-reveal before a non-empty attempt is locked.
  check(!widget->is_reveal_visible(), "reveal hidden initially");
  check(widget->reveal_agent_text().isEmpty(), "agent explanation empty before lock");
  check(widget->reveal_yours_text().isEmpty(), "attempt summary empty before lock");

  widget->set_suspect_line(10);
  widget->set_diagnosis_text(QStringLiteral("   \n "));
  check(!widget->lock_current_attempt(), "empty diagnosis rejected");
  check(!widget->is_reveal_visible(), "reveal still hidden after empty lock attempt");
  check(widget->reveal_agent_text().isEmpty(), "agent explanation still empty");

  widget->set_diagnosis_text(
      QStringLiteral("Clamping end to total_frames - 1 with i < end drops the final frame."));
  check(widget->lock_current_attempt(), "valid attempt locks");
  QApplication::processEvents();
  check(widget->is_reveal_visible(), "reveal visible after lock");
  check(widget->reveal_verdict_text().contains(QStringLiteral("Exact Hit")), "exact hit badge");
  check(widget->reveal_agent_text().contains(QStringLiteral("half-open")), "agent explanation shown");
  check(widget->reveal_yours_text().contains(QStringLiteral("final frame")), "user diagnosis shown");
  check(widget->drill_score().attempts == 1 && widget->drill_score().exact_hits == 1,
        "score updated");
  check(widget->score_summary_text().contains(QStringLiteral("1 / 1")), "score pill updated");

  widget->reset_current_drill();
  QApplication::processEvents();
  check(!widget->is_reveal_visible(), "reset hides reveal");
  check(widget->reveal_agent_text().isEmpty(), "reset clears agent explanation");
  check(widget->drill_score().attempts == 0, "reset clears score");

  QString err;
  const QString custom = QString::fromUtf8(R"json({
    "id": "smoke-custom",
    "title": "Custom smoke drill",
    "file_path": "src/demo.cpp",
    "agent_name": "smoke",
    "category": "off-by-one",
    "summary": "Check loop bound.",
    "unified_diff": "@@ -1,2 +1,2 @@\n-for (int i = 0; i < n; ++i)\n+for (int i = 0; i <= n; ++i)",
    "planted_line": 3,
    "explanation": "Loop runs one extra iteration at i == n."
  })json");
  check(widget->load_drills_from_json(custom, &err), "custom drill json loads");
  check(widget->drill_count() == 5, "custom drill appended");
  check(widget->current_drill_id() == QStringLiteral("smoke-custom"), "custom drill selected");

  if (failures == 0) std::cout << "bench_review_gui_smoke_test OK\n";
  return failures == 0 ? 0 : 1;
}
