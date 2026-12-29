// Offscreen GUI smoke for the native Command Telemetry screen (lane 27 analysis suite).

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QImage>
#include <QPixmap>
#include <QTemporaryDir>
#include <algorithm>
#include <iostream>
#include <iterator>
#include <vector>

#include "core/theme.hpp"
#include "ui/theme/theme_colors.hpp"

#if defined(__GLIBC__)
#include <malloc.h>
#endif

#if defined(QT_NETWORK_LIB) && defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include <QNetworkReply>

#include "net/api_client.hpp"
#include "screens/ca_tasks/fake_control.hpp"
#endif

#include "support/isolated_settings.hpp"
#include "screens/telemetry/register.hpp"
#include "screens/telemetry/telemetry_screen.hpp"

namespace {

int failures = 0;

void check(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "GUI SMOKE FAIL: " << msg << "\n";
    ++failures;
  }
}

#if defined(QT_NETWORK_LIB) && defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
bool waiting(const rp::dashboard::ApiClient& api) {
  for (const auto* reply : api.findChildren<QNetworkReply*>()) {
    if (reply->isRunning()) return true;
  }
  return false;
}

// One API client serves every window, and a window is destroyed when the account changes. A
// reply that comes back after its screen is gone must find nobody to call. The server here
// answers every request, so each callback would go on to draw.
void test_reply_after_the_screen_closed() {
  using namespace rp::dashboard::telemetry;
  rp::dashboard::test::FakeControl control;
  const char* asked[] = {"/bus/feed",
                         "/research/gpu-usage",
                         "/research/runs/jobs",
                         "/bench-review/trends?metric=composite_score&split=both",
                         "/hpo/studies",
                         "/workbench/runs",
                         "/playtests/sessions",
                         "/research/datasets",
                         "/hpo/studies/study_b",
                         "/workbench/runs/run_a/metrics",
                         "/workbench/runs/run_b/metrics"};
  for (const char* path : asked) control.reply(QByteArray("GET ") + path, 200, "{}");
  QObject holder;
  rp::dashboard::ApiClient* api = control.make_client(&holder);

  auto* closed = new TelemetryWidget;
  Snapshot two;
  StudyRow study_a, study_b;
  study_a.name = "study_a";
  study_b.name = "study_b";
  study_a.source = study_b.source = "hpo";
  two.studies = {study_a, study_b};
  RunRow run_a, run_b;
  run_a.id = run_a.name = "run_a";
  run_b.id = run_b.name = "run_b";
  two.runs = {run_a, run_b};
  closed->set_snapshot(two);
  closed->set_api(api);
  closed->reload();                             // the eight lists
  closed->study_combo()->setCurrentIndex(1);    // one study's detail
  closed->run_combo()->setCurrentIndex(0);
  closed->compare_combo()->setCurrentIndex(2);  // one run's numbers, and the run it is compared with
  check(waiting(*api), "the screen asked the server");
  delete closed;

  QElapsedTimer clock;
  clock.start();
  while (waiting(*api) && clock.elapsed() < 10000) QApplication::processEvents(QEventLoop::AllEvents, 20);
  QApplication::processEvents();
  check(!waiting(*api), "every request was answered after the screen closed");
  for (const char* path : asked) {
    if (control.count("GET", path) == 0) {
      std::cerr << "GUI SMOKE FAIL: not asked for " << path << "\n";
      ++failures;
    }
  }
  const auto expected = static_cast<qsizetype>(std::size(asked));
  if (control.seen().size() != expected) {
    std::cerr << "GUI SMOKE FAIL: asked for " << control.seen().size() << " things, not " << expected << ":";
    for (const auto& seen : control.seen()) std::cerr << ' ' << seen.target.constData();
    std::cerr << "\n";
    ++failures;
  }
}
#else
void test_reply_after_the_screen_closed() {}  // this build's screen asks no server
#endif

}  // namespace

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
#if defined(__GLIBC__)
  // Freed memory is overwritten, so a callback into a closed screen crashes at once instead of
  // one run in six.
  mallopt(M_PERTURB, 0xA5);
#endif
  QApplication app(argc, argv);
  test_reply_after_the_screen_closed();

  auto screen = rp::dashboard::telemetry::create_telemetry_screen();
  check(screen->descriptor().id == "telemetry", "descriptor id");
  check(screen->descriptor().group == "Command & Telemetry", "descriptor group");
  check(screen->widget() != nullptr, "widget exists");

  auto* widget = dynamic_cast<rp::dashboard::telemetry::TelemetryWidget*>(screen->widget());
  check(widget != nullptr, "widget type");
  if (!widget) return 1;

  // --- live refresh + animation are wired -----------------------------------
  check(widget->refresh_button() && widget->refresh_button()->text() == "Refresh", "refresh button");
  check(widget->refresh_timer() && widget->refresh_timer()->isActive(), "live refresh timer on");
  check(widget->animation_timer() && widget->animation_timer()->isActive(), "animation timer on");
  check(widget->tabs() && widget->tabs()->count() == 7, "seven analysis tabs");
  check(widget->agent_traces_tab() != nullptr, "agent traces tab wired");
  check(widget->live_dot() != nullptr, "live pulse dot");

  // --- fixture: every panel gets data ---------------------------------------
  using namespace rp::dashboard::telemetry;
  Snapshot snap;
  GpuSlot held;
  held.index = 0;
  held.held = true;
  held.holder = "claude";
  held.purpose = "render cast";
  held.gpu_use = 73.0;
  held.age_minutes = 12;
  GpuSlot free;
  free.index = 1;
  free.gpu_use = 4.0;
  snap.gpu_slots = {held, free};
  snap.open_claims = 2;
  snap.stale_claims = 1;
  BusEvent ev;
  ev.when = "2026-12-02T14:10";
  ev.agent = "deepseek";
  ev.kind = "CLAIM";
  ev.title = "lane 27 telemetry";
  snap.bus_events = {ev};

  StudyRow study;
  study.name = "cast_ipa";
  study.source = "hpo";
  study.trials = 30;
  study.failed = 2;
  study.has_best = true;
  study.best = 0.71;
  StudyRow study2;
  study2.name = "_agent_x";
  study2.source = "workbench";
  study2.trials = 4;
  study2.has_best = true;
  study2.best = 0.4;
  snap.studies = {study, study2};

  snap.study_detail.valid = true;
  snap.study_detail.name = "cast_ipa";
  snap.study_detail.strategy = "optuna_nsga2";
  snap.study_detail.budget = 4;
  snap.study_detail.has_best = true;
  snap.study_detail.best = 0.71;
  for (int i = 0; i < 2; ++i) {
    TrialRow trial;
    trial.index = i;
    trial.status = i == 1 ? "failed" : "ok";
    trial.fidelity = 4;
    trial.on_pareto = i == 0;
    trial.has_objective = i == 0;
    trial.objective = 0.71;
    trial.params.push_back({"workflow_defaults.cfg", "3.5"});
    trial.run_dir = "runs/trial_000";
    snap.study_detail.trials.push_back(trial);
  }
  snap.study_detail.importance = {{"cfg", 0.4, 0.8}, {"steps", 0.1, 0.2}};
  snap.study_detail.pareto = {0};

  RunRow run;
  run.id = "abc123";
  run.name = "cast run";
  run.kind = "train";
  run.status = "running";
  run.created_at = "2026-12-02T10:00:00Z";
  run.progress = 0.25;
  RunRow run2;
  run2.id = "def456";
  run2.name = "cast run 2";
  run2.kind = "train";
  run2.status = "done";
  snap.runs = {run, run2};
  MetricRow m0;
  m0.step = 0;
  m0.values = {{"loss", 1.0}};
  MetricRow m1;
  m1.step = 10;
  m1.values = {{"loss", 0.5}};
  snap.metrics = {m0, m1};
  MetricRow c0;
  c0.step = 0;
  c0.values = {{"loss", 1.2}};
  MetricRow c1;
  c1.step = 10;
  c1.values = {{"loss", 0.6}};
  snap.compare_metrics = {c0, c1};

  PlaytestRow playtest;
  playtest.id = "p1";
  playtest.title = "playtest 1";
  playtest.status = "done";
  playtest.tester = "afonso";
  playtest.prototype = "A";
  playtest.has_score = true;
  playtest.score = 3.5;
  PlaytestRow playtest2;
  playtest2.id = "p2";
  playtest2.status = "needs_review";
  playtest2.tester = "kim";
  snap.playtests = {playtest, playtest2};

  DatasetRow dataset;
  dataset.name = "e8_smoke";
  dataset.path = "sandbox/e8_smoke";
  dataset.total = 4;
  dataset.pass = 2;
  dataset.review = 1;
  dataset.excluded = 1;
  dataset.manifest_rows = 2;
  snap.datasets = {dataset};

  snap.bench_dev = {0.72, 0.75};
  snap.bench_eval = {0.60, 0.62};

  widget->set_snapshot(snap);
  widget->resize(1400, 900);
  widget->show();
  widget->repaint();

  check(widget->gpu_cards()->slot_list().size() == 2, "gpu cards got both slots");
  check(!widget->summary_label()->text().isEmpty(), "summary rendered");
  check(widget->study_combo()->count() == 2, "study combo lists studies");
  check(widget->hpo_history()->series().size() == 1, "hpo history series");
  check(widget->hpo_importance()->bars().size() == 2, "importance bars");
  check(widget->hpo_pareto()->points().size() == 1, "pareto points");
  check(widget->hpo_trials_table()->rowCount() == 2, "trial table rows");

  // Drill-down: select trial 0 and read the detail line.
  widget->hpo_trials_table()->selectRow(0);
  check(widget->selected_trial_text().contains("cfg=3.5"), "trial drill-down shows params");
  check(widget->trial_detail_label()->text().contains("Trial #0"), "detail label updated");

  // Filtering.
  widget->study_search()->setText(QStringLiteral("nomatch"));
  check(widget->study_combo()->count() == 0, "study search filters the combo");
  widget->study_search()->clear();
  check(widget->study_combo()->count() == 2, "clearing the study search restores");

  // Training: metric + compare overlay.
  check(widget->run_combo()->count() == 2, "run combo lists runs");
  check(widget->metric_combo()->count() == 1, "metric combo lists the loss key");
  check(widget->compare_combo()->count() == 3, "compare combo has none + runs");
  widget->compare_combo()->setCurrentIndex(2);  // first run after "none"
  check(widget->training_chart()->series().size() == 2, "compare overlay drawn");
  check(widget->delta_label()->text().contains("Compare"), "delta label rendered");

  // Playtests + datasets tables.
  check(widget->playtest_table()->rowCount() == 2, "playtest table rows");
  widget->playtest_search()->setText(QStringLiteral("kim"));
  check(widget->playtest_table()->rowCount() == 1, "playtest filter");
  check(widget->dataset_table()->rowCount() == 1, "dataset table rows");
  widget->dataset_search()->setText(QStringLiteral("nomatch"));
  check(widget->dataset_table()->rowCount() == 0, "dataset filter");
  widget->dataset_search()->clear();

  // Exports: CSV for every panel and PNG for every tab.
  for (const auto* panel : {"hpo", "runs", "playtests", "datasets", "bus", "studies"}) {
    const std::string csv = widget->csv_for(panel);
    check(!csv.empty() && csv.find(',') != std::string::npos, panel);
  }
  const QByteArray shot_dir = qgetenv("RP_LANE27_SHOT_DIR");
  if (!shot_dir.isEmpty()) {
    QDir().mkpath(QString::fromLocal8Bit(shot_dir));
    for (int tab = 0; tab < widget->tabs()->count(); ++tab) {
      widget->tabs()->setCurrentIndex(tab);
      widget->repaint();
      const QString path = QString::fromLocal8Bit(shot_dir) +
                           QStringLiteral("/telemetry_lane27_tab%1.png").arg(tab);
      check(widget->export_png(path), "export png per tab");
    }
  }

  // --- theme polarity & runtime theme switch (V-02 regression) --------------
  check(widget->styleSheet().isEmpty(), "no hardcoded inline stylesheet on TelemetryWidget");
  auto median_luma = [](QWidget* target) {
    const QImage img = target->grab().toImage().convertToFormat(QImage::Format_RGB32);
    std::vector<double> lumas;
    lumas.reserve(static_cast<std::size_t>((img.width() / 4 + 1) * (img.height() / 4 + 1)));
    for (int y = 0; y < img.height(); y += 4) {
      for (int x = 0; x < img.width(); x += 4) {
        const QRgb px = img.pixel(x, y);
        const double l = (0.299 * qRed(px) + 0.587 * qGreen(px) + 0.114 * qBlue(px)) / 255.0;
        lumas.push_back(l);
      }
    }
    if (lumas.empty()) return 0.0;
    std::nth_element(lumas.begin(), lumas.begin() + lumas.size() / 2, lumas.end());
    return lumas[lumas.size() / 2];
  };
  auto apply_theme = [&](const char* theme_id) {
    rp::dashboard::ThemeOptions opts;
    opts.theme_id = theme_id;
    widget->setProperty("theme_id", QString::fromLatin1(theme_id));
    widget->setProperty(rp::dashboard::ui::kThemeColorsProperty,
                        rp::dashboard::ui::theme_colors_map(opts));
    app.setStyleSheet(QString::fromStdString(rp::dashboard::stylesheet_for_theme(opts)));
    QApplication::processEvents();
    widget->repaint();
  };
  apply_theme("velvet");
  const double velvet_luma = median_luma(widget);
  const double velvet_cards_luma = median_luma(widget->gpu_cards());
  check(velvet_luma < 0.35, "velvet telemetry surface is dark");
  check(velvet_cards_luma < 0.35, "velvet gpu cards surface is dark");

  apply_theme("parchment");
  const double parchment_luma = median_luma(widget);
  const double parchment_cards_luma = median_luma(widget->gpu_cards());
  check(parchment_luma > 0.55, "parchment telemetry surface is light");
  check(parchment_cards_luma > 0.55, "parchment gpu cards surface is light");

  if (failures == 0) std::cout << "telemetry_gui_smoke_test: all passed\n";
  return failures == 0 ? 0 : 1;
}
