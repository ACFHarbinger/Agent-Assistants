// Offscreen GUI smoke for the native Report screen (#230) and Mutant Hunt (#647).

#include <QApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QTemporaryDir>
#include <QTimer>

#include <clocale>
#include <cstdlib>
#include <iostream>
#include <string>

#include "core/theme.hpp"
#include "screens/report/register.hpp"
#include "screens/report/report_screen.hpp"
#include "support/isolated_settings.hpp"
#include "ui/theme/theme_colors.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace {

using rp::dashboard::report::HuntVerdict;
using rp::dashboard::report::ReportWidget;

bool wait_for_run(ReportWidget* widget, int timeout_ms = 6000) {
  if (!widget->is_hunt_running()) return true;
  QEventLoop loop;
  QTimer timer;
  timer.setSingleShot(true);
  bool finished = false;
  QObject::connect(widget, &ReportWidget::hunt_run_finished, &loop,
                   [&](int, int) {
                     finished = true;
                     loop.quit();
                   });
  QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
  timer.start(timeout_ms);
  if (widget->is_hunt_running()) loop.exec();
  return finished || !widget->is_hunt_running();
}

void apply_look(QWidget* w, const std::string& theme_id, int width, int height) {
  rp::dashboard::ThemeOptions opts;
  opts.theme_id = theme_id;
  w->setProperty("theme_id", QString::fromStdString(theme_id));
  w->setProperty(rp::dashboard::ui::kThemeColorsProperty,
                 rp::dashboard::ui::theme_colors_map(opts));
  w->setProperty(rp::dashboard::ui::kThemeMetricsProperty,
                 rp::dashboard::ui::theme_metrics_map(opts));
  w->setStyleSheet(QString::fromStdString(rp::dashboard::stylesheet_for_theme(opts)));
  w->resize(width, height);
  w->show();
  QApplication::processEvents();
}

}  // namespace

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);
  std::setlocale(LC_NUMERIC, "C");

  auto screen = rp::dashboard::report::create_report_screen();
  int failures = 0;
  auto check = [&](bool cond, const char* msg) {
    if (!cond) {
      std::cerr << "GUI SMOKE FAIL: " << msg << "\n";
      ++failures;
    }
  };
  check(screen->descriptor().id == "report", "descriptor id");
  auto* widget = dynamic_cast<ReportWidget*>(screen->widget());
  check(widget != nullptr, "ReportWidget exists");
  if (!widget) return 1;

  // Existing Weekly Report tab still works cleanly.
  rp::dashboard::report::Metrics m;
  m.telemetry.runs = 4;
  m.telemetry.wins = 3;
  m.telemetry.losses = 1;
  m.telemetry.win_rate = 0.75;
  m.telemetry.source = "local";
  m.markdown = "# Weekly Report\nEverything healthy.";
  widget->set_metrics(m);
  check(widget->tabs() && widget->tabs()->count() == 2, "two tabs (Weekly Report + Mutant Hunt)");

  // Switch to Mutant Hunt tab.
  widget->open_mutant_hunt_tab();
  check(widget->tabs()->currentIndex() == 1, "Mutant Hunt tab active");
  check(widget->hunt_list()->count() >= 5, "built-in surviving mutants populated");
  check(!widget->hunt_original_view()->toPlainText().isEmpty(), "original source shown");
  check(widget->hunt_diff_view()->toPlainText().contains("@@"), "unified diff shown");
  check(!widget->hunt_test_editor()->toPlainText().contains("assert "),
        "zero AI-generated test assertions in initial editor");

  // 1) Weak test that passes on both -> SURVIVED
  widget->hunt_test_editor()->setPlainText(
      QStringLiteral("def test_weak():\n    assert within_budget(10, 100) is True\n"));
  widget->run_current_mutant_test();
  check(wait_for_run(widget), "weak run finished");
  check(widget->hunt_session().state_at(0)->verdict == HuntVerdict::Survived,
        "weak test reports SURVIVED");
  check(widget->hunt_verdict_pill()->text() == "SURVIVED", "verdict pill SURVIVED");

  // 2) Broken test that fails on original -> BROKEN TEST
  widget->hunt_test_editor()->setPlainText(
      QStringLiteral("def test_broken():\n    assert within_budget(10, 100) is False\n"));
  widget->run_current_mutant_test();
  check(wait_for_run(widget), "broken run finished");
  check(widget->hunt_session().state_at(0)->verdict == HuntVerdict::BrokenTest,
        "broken test reports BROKEN TEST");
  check(widget->hunt_verdict_pill()->text() == "BROKEN TEST", "verdict pill BROKEN TEST");

  // 3) Hand-written boundary test that passes on original and fails on mutant -> KILLED
  widget->hunt_test_editor()->setPlainText(
      QStringLiteral("def test_boundary():\n    assert within_budget(100, 100) is False\n"));
  widget->run_current_mutant_test();
  check(wait_for_run(widget), "killing run finished");
  check(widget->hunt_session().state_at(0)->verdict == HuntVerdict::Killed,
        "boundary test reports KILLED");
  check(widget->hunt_verdict_pill()->text() == "KILLED", "verdict pill KILLED");
  check(widget->hunt_output_view()->toPlainText().contains("Output / Traceback Diff"),
        "output contains traceback diff");
  check(widget->hunt_progress_label()->text().contains("1 / 5 killed (20.0%)"),
        "progress label updated");
  check(widget->hunt_output_view()->toPlainText().contains("PASSED 1 test function(s): test_boundary"),
        "clean original stdout in comparison");
  check(widget->hunt_output_view()->toPlainText().contains("Traceback (most recent call last):"),
        "clean mutant traceback in comparison");

  // Optional screenshot capture mode for Velvet + Parchment at 1920x1080 and 1280x800.
  const QByteArray shot_dir_env = qgetenv("RP_REPORT_SCREENSHOT_DIR");
  if (!shot_dir_env.isEmpty()) {
    const QString out_dir = QString::fromUtf8(shot_dir_env);
    QDir().mkpath(out_dir);
    for (const char* theme : {"velvet", "parchment"}) {
      for (const auto& sz : {std::pair{1920, 1080}, std::pair{1280, 800}}) {
        apply_look(widget, theme, sz.first, sz.second);
        const QString file = QStringLiteral("%1/report_mutant_hunt_%2_%3x%4.png")
                                 .arg(out_dir, QLatin1String(theme))
                                 .arg(sz.first)
                                 .arg(sz.second);
        check(widget->grab().save(file), "saved screenshot");
      }
    }
  }

  // 4) Load custom JSONL file filtering to SURVIVED and execute test.
  QTemporaryDir tmp;
  check(tmp.isValid(), "temp dir valid");
  const QString jsonl_path = tmp.filePath(QStringLiteral("mutants.jsonl"));
  QFile jf(jsonl_path);
  check(jf.open(QIODevice::WriteOnly), "open temp jsonl");
  jf.write(
      "{\"id\":\"k1\",\"status\":\"KILLED\",\"file\":\"a.py\","
      "\"original_source\":\"def f(x):\\n    return x\\n\","
      "\"mutant_source\":\"def f(x):\\n    return x + 1\\n\"}\n"
      "{\"id\":\"s1\",\"title\":\"Strict gt\",\"kind\":\"boundary\",\"file\":\"gt.py\","
      "\"function\":\"is_gt\",\"status\":\"SURVIVED\","
      "\"original_source\":\"def is_gt(x):\\n    return x > 0\\n\","
      "\"mutant_source\":\"def is_gt(x):\\n    return x >= 0\\n\"}\n");
  jf.close();
  QString load_err;
  check(widget->load_mutant_file(jsonl_path, &load_err), "load JSONL file");
  check(widget->hunt_list()->count() == 1, "JSONL filtered to 1 survivor");
  widget->hunt_test_editor()->setPlainText(
      QStringLiteral("def test_zero():\n    assert is_gt(0) is False\n"));
  widget->run_current_mutant_test();
  check(wait_for_run(widget), "loaded JSONL mutant run finished");
  check(widget->hunt_session().state_at(0)->verdict == HuntVerdict::Killed,
        "loaded JSONL mutant killed");

  widget->reset_builtin_mutants();
  check(widget->hunt_list()->count() >= 5, "reset restores built-in mutants");

  if (failures == 0) std::cout << "report_gui_smoke_test OK\n";
  return failures == 0 ? 0 : 1;
}
