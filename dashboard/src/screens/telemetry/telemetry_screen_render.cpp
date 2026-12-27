// Command Telemetry screen: dense read-only view over the control server's telemetry routes.
// Lane 24 built the first generation; lane 27 adds the analysis suite (filters, cross-run
// comparison, drill-down, CSV/PNG export) and the extra read-only sources (GPU usage, bus feed,
// dataset stats). Every panel renders from a Snapshot, so the offscreen tests drive it with a
// fixture and the live path just fills the same Snapshot from the API.

#include "telemetry_screen.hpp"

#include <QDir>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QPixmap>
#include <QSignalBlocker>
#include <QStringList>
#include <QVBoxLayout>
#include <QUrl>
#include <QFont>

#include <algorithm>
#include <cmath>
#include <fstream>

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include "net/api_client.hpp"
#endif

namespace rp::dashboard::telemetry {

namespace {

constexpr std::size_t kSparkPoints = 120;

QString num(double value, int decimals = 4) { return QString::number(value, 'f', decimals); }

void add_row(QTableWidget* table, int row, const QStringList& cells) {
  for (int col = 0; col < cells.size(); ++col) {
    auto* item = new QTableWidgetItem(cells[col]);
    table->setItem(row, col, item);
  }
}

}  // namespace

void TelemetryWidget::render() {
  if (!loaded_ && snapshot_.gpu_slots.empty() && snapshot_.studies.empty() &&
      snapshot_.runs.empty()) {
    summary_->setText(QStringLiteral("waiting for data…"));
    live_dot_->set_active(false);
  } else {
    const int held = static_cast<int>(std::count_if(
        snapshot_.gpu_slots.begin(), snapshot_.gpu_slots.end(),
        [](const GpuSlot& s) { return s.held; }));
    int util = 0;
    for (const auto& s : snapshot_.gpu_slots)
      if (s.gpu_use >= 0.0) util = std::max(util, static_cast<int>(std::lround(s.gpu_use)));
    summary_->setText(QStringLiteral("GPU %1/%2 held · max util %3% · %4 open claims (%5 stale) · %6 jobs")
                          .arg(held)
                          .arg(static_cast<int>(snapshot_.gpu_slots.size()))
                          .arg(util)
                          .arg(snapshot_.open_claims)
                          .arg(snapshot_.stale_claims)
                          .arg(static_cast<int>(snapshot_.jobs.size())) +
                      QStringLiteral(" · %1 studies · %2 runs · %3 playtests · %4 datasets")
                          .arg(static_cast<int>(snapshot_.studies.size()))
                          .arg(static_cast<int>(snapshot_.runs.size()))
                          .arg(static_cast<int>(snapshot_.playtests.size()))
                          .arg(static_cast<int>(snapshot_.datasets.size())));
    live_dot_->set_active(true);
  }
  gpu_cards_->set_slots(snapshot_.gpu_slots);
  render_overview();
  render_hpo();
  render_training();
  render_benchmarks();
  render_playtests();
  render_datasets();
}

void TelemetryWidget::render_overview() {
  std::vector<std::string> lines;
  const std::string query = bus_search_->text().toStdString();
  for (const auto& ev : filter_events(snapshot_.bus_events, query)) {
    lines.push_back(ev.when + " · " + ev.agent + " · " + ev.kind + " · " + ev.title);
  }
  bus_log_->set_events(lines);
  overview_bench_dev_->set_series(decimate_minmax(snapshot_.bench_dev, kSparkPoints),
                                  "DEV composite");
  overview_bench_eval_->set_series(decimate_minmax(snapshot_.bench_eval, kSparkPoints),
                                   "EVAL composite");
  int with_score = 0;
  double score_sum = 0.0;
  for (const auto& pt : snapshot_.playtests) {
    if (!pt.has_score) continue;
    with_score += 1;
    score_sum += pt.score;
  }
  playtest_summary_->setText(
      QStringLiteral("Playtests: %1 sessions, %2 scored, avg %3")
          .arg(static_cast<int>(snapshot_.playtests.size()))
          .arg(with_score)
          .arg(with_score ? num(score_sum / with_score, 2) : QStringLiteral("—")));
  int64_t total = 0;
  for (const auto& ds : snapshot_.datasets) total += ds.total;
  dataset_summary_->setText(QStringLiteral("Datasets: %1 manifests, %2 screened images")
                                .arg(static_cast<int>(snapshot_.datasets.size()))
                                .arg(static_cast<qlonglong>(total)));
}

void TelemetryWidget::refresh_study_combo() {
  const std::string selected = study_combo_->currentData().toString().toStdString();
  const std::string query = study_search_->text().toStdString();
  QSignalBlocker block(study_combo_);
  study_combo_->clear();
  const auto filtered = filter_studies(snapshot_.studies, query);
  for (const auto& row : filtered)
    study_combo_->addItem(QString::fromStdString(row.name), QString::fromStdString(row.name));
  for (int i = 0; i < study_combo_->count(); ++i) {
    if (study_combo_->itemData(i).toString().toStdString() == selected) {
      study_combo_->setCurrentIndex(i);
      break;
    }
  }
}

void TelemetryWidget::refresh_run_combo() {
  const std::string selected = run_combo_->currentData().toString().toStdString();
  const std::string compare = compare_combo_->currentData().toString().toStdString();
  const auto filtered = filter_runs(snapshot_.runs, run_search_->text().toStdString());
  auto fill = [&](QComboBox* box, const std::string& keep, bool add_none) {
    QSignalBlocker block(box);
    box->clear();
    if (add_none) box->addItem(QStringLiteral("compare: none"), QString());
    for (const auto& row : filtered)
      box->addItem(QString::fromStdString(row.id.empty() ? row.name : row.id),
                   QString::fromStdString(row.id));
    for (int i = 0; i < box->count(); ++i) {
      if (box->itemData(i).toString().toStdString() == keep) {
        box->setCurrentIndex(i);
        break;
      }
    }
  };
  fill(run_combo_, selected, false);
  fill(compare_combo_, compare, true);
}

void TelemetryWidget::refresh_metric_combo() {
  const std::string selected = metric_combo_->currentText().toStdString();
  QSignalBlocker block(metric_combo_);
  metric_combo_->clear();
  for (const auto& key : metric_keys(snapshot_.metrics))
    metric_combo_->addItem(QString::fromStdString(key));
  for (int i = 0; i < metric_combo_->count(); ++i) {
    if (metric_combo_->itemText(i).toStdString() == selected) {
      metric_combo_->setCurrentIndex(i);
      break;
    }
  }
}

void TelemetryWidget::render_hpo() {
  refresh_study_combo();
  const auto& detail = snapshot_.study_detail;
  const auto history = trial_history_series(detail);
  std::vector<PlotSeries> plot;
  for (const auto& series : history) plot.push_back({"objective", series.xs, series.ys, theme::kCyan});
  hpo_history_->set_series(plot, QStringLiteral("trial index").toStdString(),
                           QStringLiteral("objective").toStdString());
  std::vector<BarChartWidget::Bar> bars;
  for (const auto& row : detail.importance) bars.push_back({row.param, row.eta2});
  hpo_importance_->set_bars(bars);
  std::vector<ScatterWidget::Point> points;
  for (const auto& trial : detail.trials) {
    if (!trial.has_objective) continue;
    ScatterWidget::Point point;
    point.x = trial.index + 1;
    point.y = trial.objective;
    point.highlight = trial.on_pareto;
    point.label = "#" + std::to_string(trial.index);
    points.push_back(point);
  }
  hpo_pareto_->set_points(points, QStringLiteral("trial").toStdString(),
                           QStringLiteral("objective").toStdString());
  hpo_trials_->setRowCount(static_cast<int>(detail.trials.size()));
  for (int row = 0; row < static_cast<int>(detail.trials.size()); ++row) {
    const auto& trial = detail.trials[static_cast<std::size_t>(row)];
    QString params;
    for (const auto& p : trial.params) {
      if (!params.isEmpty()) params += QStringLiteral(", ");
      params += QString::fromStdString(p.key + "=" + p.value);
    }
    add_row(hpo_trials_, row,
            {QString::number(trial.index), QString::fromStdString(trial.status),
             trial.has_objective ? num(trial.objective) : QStringLiteral("—"),
             QString::number(trial.fidelity), trial.on_pareto ? QStringLiteral("yes") : QString(),
             params});
  }
  trial_detail_->setText(selected_trial_text());
}

QString TelemetryWidget::selected_trial_text() const {
  const int row = hpo_trials_ ? hpo_trials_->currentRow() : -1;
  const auto& trials = snapshot_.study_detail.trials;
  if (row < 0 || row >= static_cast<int>(trials.size())) {
    return QStringLiteral("Select a trial to see its parameters and run directory.");
  }
  const auto& trial = trials[static_cast<std::size_t>(row)];
  QString params;
  for (const auto& p : trial.params) {
    if (!params.isEmpty()) params += QStringLiteral(" · ");
    params += QString::fromStdString(p.key + "=" + p.value);
  }
  QString text = QStringLiteral("Trial #%1 · %2 · objective %3 · fidelity %4")
                     .arg(trial.index)
                     .arg(QString::fromStdString(trial.status.empty() ? "?" : trial.status),
                          trial.has_objective ? num(trial.objective) : QStringLiteral("—"),
                          QString::number(trial.fidelity));
  if (!params.isEmpty()) text += QStringLiteral(" · %1").arg(params);
  if (!trial.run_dir.empty()) text += QStringLiteral(" · runs: %1").arg(QString::fromStdString(trial.run_dir));
  if (!trial.error.empty()) text += QStringLiteral(" · error: %1").arg(QString::fromStdString(trial.error));
  return text;
}

void TelemetryWidget::render_training() {
  refresh_run_combo();
  refresh_metric_combo();
  const QString key = metric_combo_->count() ? metric_combo_->currentText() : QString();
  std::vector<PlotSeries> plot;
  if (!key.isEmpty()) {
    auto first = series_for_key(snapshot_.metrics, key.toStdString());
    if (!first.xs.empty()) plot.push_back({first.key, first.xs, first.ys, theme::kCyan});
    auto second = series_for_key(snapshot_.compare_metrics, key.toStdString());
    if (!second.xs.empty()) plot.push_back({"compare", second.xs, second.ys, theme::kMagenta});
  }
  training_chart_->set_series(plot, QStringLiteral("step").toStdString(), key.toStdString());
  if (plot.size() == 2) {
    ChartSeries a{plot[0].label, plot[0].xs, plot[0].ys};
    ChartSeries b{plot[1].label, plot[1].xs, plot[1].ys};
    auto delta = compare_series(a, b);
    delta_label_->setText(QStringLiteral("Compare: %1 aligned steps · mean Δ %2 · last Δ %3 · max |Δ| %4")
                              .arg(delta.n)
                              .arg(num(delta.mean_delta), num(delta.last_delta), num(delta.max_abs_delta)));
  } else {
    delta_label_->setText(QStringLiteral("Pick a metric and a second run to compare; "
                                         "curves share the step axis."));
  }
  runs_table_->setRowCount(static_cast<int>(snapshot_.runs.size()));
  for (int row = 0; row < static_cast<int>(snapshot_.runs.size()); ++row) {
    const auto& run = snapshot_.runs[static_cast<std::size_t>(row)];
    add_row(runs_table_, row,
            {QString::fromStdString(run.id), QString::fromStdString(run.name),
             QString::fromStdString(run.kind), QString::fromStdString(run.status),
             QString::fromStdString(run.created_at), num(run.progress, 2)});
  }
}

void TelemetryWidget::render_benchmarks() {
  bench_dev_sparkline_->set_series(decimate_minmax(snapshot_.bench_dev, kSparkPoints),
                                   "DEV composite");
  bench_eval_sparkline_->set_series(decimate_minmax(snapshot_.bench_eval, kSparkPoints),
                                    "EVAL composite");
  std::vector<double> bests;
  for (const auto& study : snapshot_.studies)
    if (study.has_best) bests.push_back(study.best);
  bench_fan_->set_bands(fan_bands(bests, 5));
  std::vector<std::array<double, 3>> cloud;
  for (const auto& study : snapshot_.studies)
    cloud.push_back({static_cast<double>(study.trials), static_cast<double>(study.failed),
                     study.has_best ? study.best : 0.0});
  bench_cloud_->set_points(project_cloud(cloud, 0.6, 0.5, 40.0));
}

void TelemetryWidget::render_playtests() {
  const auto filtered = filter_playtests(snapshot_.playtests, playtest_search_->text().toStdString());
  playtest_table_->setRowCount(static_cast<int>(filtered.size()));
  for (int row = 0; row < static_cast<int>(filtered.size()); ++row) {
    const auto& session = filtered[static_cast<std::size_t>(row)];
    add_row(playtest_table_, row,
            {QString::fromStdString(session.id), QString::fromStdString(session.status),
             QString::fromStdString(session.tester), QString::fromStdString(session.prototype),
             session.has_score ? num(session.score, 2) : QStringLiteral("—"),
             QString::fromStdString(session.created_at)});
  }
  playtest_summary_->setText(QStringLiteral("%1 of %2 sessions shown")
                                 .arg(static_cast<int>(filtered.size()))
                                 .arg(static_cast<int>(snapshot_.playtests.size())));
}

void TelemetryWidget::render_datasets() {
  const std::string query = dataset_search_->text().toStdString();
  std::vector<DatasetRow> filtered;
  for (const auto& row : snapshot_.datasets)
    if (matches_query(row.name + " " + row.path, query)) filtered.push_back(row);
  dataset_table_->setRowCount(static_cast<int>(filtered.size()));
  for (int row = 0; row < static_cast<int>(filtered.size()); ++row) {
    const auto& ds = filtered[static_cast<std::size_t>(row)];
    add_row(dataset_table_, row,
            {QString::fromStdString(ds.name), QString::fromStdString(ds.path),
             QString::number(ds.total), QString::number(ds.pass), QString::number(ds.review),
             QString::number(ds.excluded), QString::fromStdString(ds.created_at)});
  }
  dataset_summary_->setText(QStringLiteral("%1 of %2 datasets shown")
                                .arg(static_cast<int>(filtered.size()))
                                .arg(static_cast<int>(snapshot_.datasets.size())));
}

std::string TelemetryWidget::csv_for(const std::string& panel) const {
  std::vector<std::vector<std::string>> rows;
  if (panel == "hpo") {
    for (const auto& trial : snapshot_.study_detail.trials) {
      std::string params;
      for (const auto& p : trial.params) {
        if (!params.empty()) params += "; ";
        params += p.key + "=" + p.value;
      }
      rows.push_back({std::to_string(trial.index), trial.status,
                      trial.has_objective ? std::to_string(trial.objective) : "",
                      std::to_string(trial.fidelity), trial.on_pareto ? "yes" : "", params,
                      trial.run_dir, trial.error});
    }
    return to_csv({"trial", "status", "objective", "fidelity", "pareto", "params", "run_dir", "error"},
                  rows);
  }
  if (panel == "runs") {
    for (const auto& run : snapshot_.runs)
      rows.push_back({run.id, run.name, run.kind, run.status, run.created_at,
                      std::to_string(run.progress)});
    return to_csv({"id", "name", "kind", "status", "created", "progress"}, rows);
  }
  if (panel == "playtests") {
    for (const auto& session : snapshot_.playtests)
      rows.push_back({session.id, session.title, session.status, session.tester,
                      session.prototype, session.build, session.created_at,
                      session.has_score ? std::to_string(session.score) : ""});
    return to_csv({"id", "title", "status", "tester", "prototype", "build", "created", "score"},
                  rows);
  }
  if (panel == "datasets") {
    for (const auto& ds : snapshot_.datasets)
      rows.push_back({ds.name, ds.path, std::to_string(ds.total), std::to_string(ds.pass),
                      std::to_string(ds.review), std::to_string(ds.excluded),
                      std::to_string(ds.manifest_rows), ds.created_at});
    return to_csv({"dataset", "path", "total", "pass", "review", "excluded", "manifest_rows",
                   "created"},
                  rows);
  }
  if (panel == "bus") {
    for (const auto& ev : snapshot_.bus_events)
      rows.push_back({ev.when, ev.agent, ev.kind, ev.title});
    return to_csv({"when", "agent", "kind", "title"}, rows);
  }
  if (panel == "studies") {
    for (const auto& study : snapshot_.studies)
      rows.push_back({study.name, study.source, std::to_string(study.trials),
                      std::to_string(study.failed), study.has_best ? std::to_string(study.best) : ""});
    return to_csv({"study", "source", "trials", "failed", "best"}, rows);
  }
  if (panel == "agent_traces" && agent_traces_tab_) {
    return agent_traces_tab_->csv_for("sessions");
  }
  return {};
}

void TelemetryWidget::export_csv(const std::string& panel) {
  const QString path = QFileDialog::getSaveFileName(
      this, QStringLiteral("Export CSV"),
      QDir::homePath() + QStringLiteral("/RoguePlay-Data/screenshots/telemetry_") +
          QString::fromStdString(panel) + QStringLiteral(".csv"),
      QStringLiteral("CSV (*.csv)"));
  if (path.isEmpty()) return;
  std::ofstream out(path.toStdString(), std::ios::binary);
  out << csv_for(panel);
}

bool TelemetryWidget::export_png(const QString& path) {
  if (path.isEmpty()) return false;
  const QPixmap shot = grab();
  return shot.save(path);
}

void TelemetryWidget::export_png_dialog() {
  const QString path = QFileDialog::getSaveFileName(
      this, QStringLiteral("Export PNG"),
      QDir::homePath() + QStringLiteral("/RoguePlay-Data/screenshots/telemetry.png"),
      QStringLiteral("PNG (*.png)"));
  if (!path.isEmpty()) export_png(path);
}

void TelemetryWidget::select_study(const std::string& name) {
  for (int i = 0; i < study_combo_->count(); ++i) {
    if (study_combo_->itemData(i).toString().toStdString() == name) {
      study_combo_->setCurrentIndex(i);
      return;
    }
  }
}

void TelemetryWidget::select_run(const std::string& id) {
  for (int i = 0; i < run_combo_->count(); ++i) {
    if (run_combo_->itemData(i).toString().toStdString() == id) {
      run_combo_->setCurrentIndex(i);
      return;
    }
  }
}

void TelemetryWidget::select_metric(const std::string& key) {
  for (int i = 0; i < metric_combo_->count(); ++i) {
    if (metric_combo_->itemText(i).toStdString() == key) {
      metric_combo_->setCurrentIndex(i);
      return;
    }
  }
}

TelemetryScreen::TelemetryScreen(QWidget* parent) { widget_ = new TelemetryWidget(parent); }

rp::dashboard::ScreenDescriptor TelemetryScreen::descriptor() const {
  return {"telemetry", "Command Telemetry", "Command & Telemetry",
          "Dense live view with analysis: GPU slots/utilisation, HPO studies, training runs, "
          "benchmarks, playtests, datasets, agent bus (read-only)"};
}

void TelemetryScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  ctx_ = ctx;
  widget_->set_api(ctx.api);
  widget_->set_navigate(ctx.navigate);
}

void TelemetryScreen::on_activated(const rp::dashboard::NavigationRequest&) { widget_->reload(); }

}  // namespace rp::dashboard::telemetry
