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

constexpr int kRefreshMs = 2000;
constexpr int kAnimationMs = 120;
constexpr std::size_t kLogCap = 200;

QLabel* panel_title(QWidget* parent, const QString& text) {
  auto* label = new QLabel(text, parent);
  QFont f = label->font();
  f.setBold(true);
  label->setFont(f);
  return label;
}

QTableWidget* make_table(QWidget* parent, const QStringList& headers) {
  auto* table = new QTableWidget(parent);
  table->setColumnCount(headers.size());
  table->setHorizontalHeaderLabels(headers);
  table->setEditTriggers(QAbstractItemView::NoEditTriggers);
  table->setSelectionBehavior(QAbstractItemView::SelectRows);
  table->setSelectionMode(QAbstractItemView::SingleSelection);
  table->setAlternatingRowColors(true);
  table->horizontalHeader()->setStretchLastSection(true);
  table->verticalHeader()->setVisible(false);
  table->setShowGrid(false);
  return table;
}

}  // namespace

TelemetryWidget::TelemetryWidget(QWidget* parent) : QWidget(parent) {
  build_ui();
  timer_ = new QTimer(this);
  timer_->setInterval(kRefreshMs);
  connect(timer_, &QTimer::timeout, this, [this] { reload(); });
  timer_->start();
  animation_timer_ = new QTimer(this);
  animation_timer_->setInterval(kAnimationMs);
  connect(animation_timer_, &QTimer::timeout, this, [this] {
    pulse_phase_ = std::fmod(pulse_phase_ + 0.05, 1.0);
    gpu_cards_->set_pulse(0.5 + 0.5 * std::sin(pulse_phase_ * 2.0 * M_PI));
    live_dot_->set_phase(pulse_phase_);
    const double scan = loaded_ ? std::fmod(pulse_phase_ * 3.0, 1.0) : -1.0;
    hpo_history_->set_scan(scan);
    training_chart_->set_scan(scan);
  });
  animation_timer_->start();
}

void TelemetryWidget::build_ui() {
  // Local dense-terminal palette (lane-24 look, lane-27 pass): the panels paint their own
  // dark navy, so the surrounding widgets must not fall back to the light app palette.
  setStyleSheet(QStringLiteral(R"(
    QWidget { background: #0d1117; color: #d6e2f5; }
    QTabWidget::pane { border: 1px solid #2a3449; }
    QTabBar::tab { background: #161c28; color: #d6e2f5; padding: 5px 12px;
                   border: 1px solid #2a3449; }
    QTabBar::tab:selected { background: #2a3449; color: #38e0ff; }
    QTableWidget { background: #161c28; alternate-background-color: #1a2232;
                   gridline-color: #2a3449; color: #d6e2f5;
                   selection-background-color: #2a3449; selection-color: #38e0ff; }
    QTableWidget::item { padding: 2px 4px; }
    QHeaderView::section { background: #222a3c; color: #d6e2f5;
                           border: 1px solid #2a3449; padding: 3px 4px; }
    QLineEdit, QComboBox { background: #161c28; color: #d6e2f5;
                           border: 1px solid #2a3449; padding: 2px 4px; }
    QComboBox QAbstractItemView { background: #161c28; color: #d6e2f5;
                                  selection-background-color: #2a3449; }
    QPushButton { background: #222a3c; color: #d6e2f5; border: 1px solid #2a3449;
                  padding: 3px 9px; }
    QPushButton:hover { background: #2a3449; color: #38e0ff; }
    QLabel, QCheckBox { background: transparent; color: #d6e2f5; }
  )"));
  auto* layout = new QVBoxLayout(this);
  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  layout->addWidget(status_strip_);

  auto* header = new QHBoxLayout();
  auto* title = new QLabel(QStringLiteral("COMMAND TELEMETRY"), this);
  QFont title_font = title->font();
  title_font.setBold(true);
  title_font.setPointSize(title_font.pointSize() + 2);
  title->setFont(title_font);
  header->addWidget(title);
  live_dot_ = new PulseDot(this);
  header->addWidget(live_dot_);
  summary_ = new QLabel(this);
  summary_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  header->addWidget(summary_, 1);
  error_label_ = new QLabel(this);
  error_label_->setStyleSheet(QStringLiteral("color: #ff6060;"));
  header->addWidget(error_label_);
  refresh_btn_ = new QPushButton(QStringLiteral("Refresh"), this);
  connect(refresh_btn_, &QPushButton::clicked, this, [this] { reload(); });
  header->addWidget(refresh_btn_);
  export_png_btn_ = new QPushButton(QStringLiteral("Export PNG"), this);
  connect(export_png_btn_, &QPushButton::clicked, this, [this] { export_png_dialog(); });
  header->addWidget(export_png_btn_);
  layout->addLayout(header);

  pinned_watch_strip_ = new PinnedAgentWatchStrip(this);
  layout->addWidget(pinned_watch_strip_);

  tabs_ = new QTabWidget(this);
  tabs_->addTab(build_overview(), QStringLiteral("Overview"));
  tabs_->addTab(build_hpo(), QStringLiteral("HPO analysis"));
  tabs_->addTab(build_training(), QStringLiteral("Training runs"));
  tabs_->addTab(build_benchmarks(), QStringLiteral("Benchmarks"));
  tabs_->addTab(build_playtests(), QStringLiteral("Playtests"));
  tabs_->addTab(build_datasets(), QStringLiteral("Datasets"));
  agent_traces_tab_ = new AgentTracesTab(this);
  tabs_->addTab(agent_traces_tab_, QStringLiteral("Agent Traces"));
  connect(agent_traces_tab_, &AgentTracesTab::watch_tiles_updated, pinned_watch_strip_,
          &PinnedAgentWatchStrip::set_tiles);
  connect(pinned_watch_strip_, &PinnedAgentWatchStrip::jump_requested, this,
          [this](const QString& agent, const QString& session_id) {
            tabs_->setCurrentWidget(agent_traces_tab_);
            agent_traces_tab_->focus_agent_session(agent.toStdString(), session_id.toStdString());
          });
  connect(pinned_watch_strip_, &PinnedAgentWatchStrip::unpin_requested, this,
          [this](const QString& agent) { agent_traces_tab_->toggle_pin_agent(agent.toStdString()); });
  connect(pinned_watch_strip_, &PinnedAgentWatchStrip::open_output_requested, this,
          [this](const QString& agent, const QString& output_path, const QString& artifact_path) {
            PinnedWatchTile tile;
            tile.agent = agent.toStdString();
            tile.latest_output = output_path.toStdString();
            tile.latest_artifact = artifact_path.toStdString();
            const QuickOpenTarget target = resolve_quick_open_target(tile);
            if (target.kind == QuickOpenTarget::Kind::ArtifactPreview) {
              agent_traces_tab_->open_artifact_preview_path(target.artifact_path);
            } else if (target.kind == QuickOpenTarget::Kind::Navigate && navigate_) {
              navigate_(target.nav);
            }
          });
  pinned_watch_strip_->set_tiles(agent_traces_tab_->watch_tiles());
  connect(tabs_, &QTabWidget::currentChanged, this, [this](int) {
    if (api_ && tabs_->currentWidget() == agent_traces_tab_) agent_traces_tab_->reload();
  });
  layout->addWidget(tabs_, 1);
}

QWidget* TelemetryWidget::build_overview() {
  auto* page = new QWidget(this);
  auto* grid = new QGridLayout(page);
  grid->addWidget(panel_title(page, QStringLiteral("GPU slots · utilisation")), 0, 0, 1, 2);
  grid->addWidget(panel_title(page, QStringLiteral("Agent bus · live feed")), 0, 2);
  gpu_cards_ = new SlotCardsWidget(page);
  grid->addWidget(gpu_cards_, 1, 0, 1, 2);
  auto* bus_col = new QVBoxLayout();
  bus_search_ = new QLineEdit(page);
  bus_search_->setPlaceholderText(QStringLiteral("filter bus events…"));
  connect(bus_search_, &QLineEdit::textChanged, this, [this] { render_overview(); });
  bus_col->addWidget(bus_search_);
  bus_log_ = new LiveLogWidget(page);
  bus_col->addWidget(bus_log_, 1);
  grid->addLayout(bus_col, 1, 2, 2, 1);
  grid->addWidget(panel_title(page, QStringLiteral("DEV composite trend")), 4, 0);
  grid->addWidget(panel_title(page, QStringLiteral("EVAL composite trend")), 4, 1);
  overview_bench_dev_ = new SparklineWidget(page);
  overview_bench_eval_ = new SparklineWidget(page);
  grid->addWidget(overview_bench_dev_, 5, 0);
  grid->addWidget(overview_bench_eval_, 5, 1);
  playtest_summary_ = new QLabel(page);
  dataset_summary_ = new QLabel(page);
  grid->addWidget(playtest_summary_, 6, 0);
  grid->addWidget(dataset_summary_, 6, 1);
  grid->setRowStretch(5, 1);
  grid->setColumnStretch(0, 3);
  grid->setColumnStretch(1, 3);
  grid->setColumnStretch(2, 4);
  gpu_cards_->setMinimumWidth(480);
  return page;
}

QWidget* TelemetryWidget::build_hpo() {
  auto* page = new QWidget(this);
  auto* layout = new QVBoxLayout(page);
  auto* filters = new QHBoxLayout();
  study_search_ = new QLineEdit(page);
  study_search_->setPlaceholderText(QStringLiteral("filter studies…"));
  connect(study_search_, &QLineEdit::textChanged, this, [this] {
    refresh_study_combo();
    render_hpo();
  });
  filters->addWidget(study_search_);
  study_combo_ = new QComboBox(page);
  connect(study_combo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] {
    if (api_) load_study_detail();
    render_hpo();
  });
  filters->addWidget(study_combo_, 1);
  auto* csv = new QPushButton(QStringLiteral("Export CSV"), page);
  connect(csv, &QPushButton::clicked, this, [this] { export_csv("hpo"); });
  filters->addWidget(csv);
  layout->addLayout(filters);

  auto* grid = new QGridLayout();
  grid->addWidget(panel_title(page, QStringLiteral("Trial history")), 0, 0, 1, 2);
  grid->addWidget(panel_title(page, QStringLiteral("Parameter importance")), 0, 2);
  hpo_history_ = new LineChartWidget(page);
  hpo_importance_ = new BarChartWidget(page);
  grid->addWidget(hpo_history_, 1, 0, 1, 2);
  grid->addWidget(hpo_importance_, 1, 2);
  grid->addWidget(panel_title(page, QStringLiteral("Pareto front")), 2, 0);
  grid->addWidget(panel_title(page, QStringLiteral("Trials (drill-down: select a row)")), 2, 1, 1, 2);
  hpo_pareto_ = new ScatterWidget(page);
  hpo_trials_ = make_table(page, {QStringLiteral("trial"), QStringLiteral("status"),
                                  QStringLiteral("objective"), QStringLiteral("fidelity"),
                                  QStringLiteral("pareto"), QStringLiteral("params")});
  grid->addWidget(hpo_pareto_, 3, 0);
  grid->addWidget(hpo_trials_, 3, 1, 1, 2);
  connect(hpo_trials_, &QTableWidget::itemSelectionChanged, this, [this] {
    trial_detail_->setText(selected_trial_text());
  });
  trial_detail_ = new QLabel(page);
  trial_detail_->setWordWrap(true);
  layout->addLayout(grid, 1);
  layout->addWidget(trial_detail_);
  return page;
}

QWidget* TelemetryWidget::build_training() {
  auto* page = new QWidget(this);
  auto* layout = new QVBoxLayout(page);
  auto* filters = new QHBoxLayout();
  run_search_ = new QLineEdit(page);
  run_search_->setPlaceholderText(QStringLiteral("filter runs…"));
  connect(run_search_, &QLineEdit::textChanged, this, [this] {
    refresh_run_combo();
    render_training();
  });
  filters->addWidget(run_search_);
  run_combo_ = new QComboBox(page);
  connect(run_combo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] {
    if (api_) load_run_metrics();
    render_training();
  });
  filters->addWidget(run_combo_, 1);
  compare_combo_ = new QComboBox(page);
  compare_combo_->setToolTip(QStringLiteral("compare with…"));
  connect(compare_combo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] {
    if (api_) load_run_metrics();
    render_training();
  });
  filters->addWidget(compare_combo_, 1);
  metric_combo_ = new QComboBox(page);
  connect(metric_combo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          [this] { render_training(); });
  filters->addWidget(metric_combo_, 1);
  auto* csv = new QPushButton(QStringLiteral("Export CSV"), page);
  connect(csv, &QPushButton::clicked, this, [this] { export_csv("runs"); });
  filters->addWidget(csv);
  layout->addLayout(filters);

  training_chart_ = new LineChartWidget(page);
  delta_label_ = new QLabel(page);
  delta_label_->setWordWrap(true);
  layout->addWidget(training_chart_, 1);
  layout->addWidget(delta_label_);
  runs_table_ = make_table(page, {QStringLiteral("id"), QStringLiteral("name"),
                                  QStringLiteral("kind"), QStringLiteral("status"),
                                  QStringLiteral("created"), QStringLiteral("progress")});
  layout->addWidget(runs_table_, 1);
  return page;
}

QWidget* TelemetryWidget::build_benchmarks() {
  auto* page = new QWidget(this);
  auto* layout = new QVBoxLayout(page);
  auto* grid = new QGridLayout();
  grid->addWidget(panel_title(page, QStringLiteral("DEV composite trend")), 0, 0);
  grid->addWidget(panel_title(page, QStringLiteral("EVAL composite trend")), 0, 1);
  bench_dev_sparkline_ = new SparklineWidget(page);
  bench_eval_sparkline_ = new SparklineWidget(page);
  grid->addWidget(bench_dev_sparkline_, 1, 0);
  grid->addWidget(bench_eval_sparkline_, 1, 1);
  grid->addWidget(panel_title(page, QStringLiteral("Best-score fan (studies)")), 2, 0);
  grid->addWidget(panel_title(page, QStringLiteral("Study cloud (trials/failed/best)")), 2, 1);
  bench_fan_ = new FanChartWidget(page);
  bench_cloud_ = new CloudWidget(page);
  grid->addWidget(bench_fan_, 3, 0);
  grid->addWidget(bench_cloud_, 3, 1);
  layout->addLayout(grid, 1);
  auto* csv = new QPushButton(QStringLiteral("Export CSV"), page);
  connect(csv, &QPushButton::clicked, this, [this] { export_csv("studies"); });
  layout->addWidget(csv);
  return page;
}

QWidget* TelemetryWidget::build_playtests() {
  auto* page = new QWidget(this);
  auto* layout = new QVBoxLayout(page);
  auto* filters = new QHBoxLayout();
  playtest_search_ = new QLineEdit(page);
  playtest_search_->setPlaceholderText(QStringLiteral("filter sessions…"));
  connect(playtest_search_, &QLineEdit::textChanged, this, [this] { render_playtests(); });
  filters->addWidget(playtest_search_);
  auto* csv = new QPushButton(QStringLiteral("Export CSV"), page);
  connect(csv, &QPushButton::clicked, this, [this] { export_csv("playtests"); });
  filters->addWidget(csv);
  layout->addLayout(filters);
  playtest_summary_ = new QLabel(page);
  layout->addWidget(playtest_summary_);
  playtest_table_ = make_table(page, {QStringLiteral("id"), QStringLiteral("status"),
                                      QStringLiteral("tester"), QStringLiteral("prototype"),
                                      QStringLiteral("score"), QStringLiteral("created")});
  layout->addWidget(playtest_table_, 1);
  return page;
}

QWidget* TelemetryWidget::build_datasets() {
  auto* page = new QWidget(this);
  auto* layout = new QVBoxLayout(page);
  auto* filters = new QHBoxLayout();
  dataset_search_ = new QLineEdit(page);
  dataset_search_->setPlaceholderText(QStringLiteral("filter datasets…"));
  connect(dataset_search_, &QLineEdit::textChanged, this, [this] { render_datasets(); });
  filters->addWidget(dataset_search_);
  auto* csv = new QPushButton(QStringLiteral("Export CSV"), page);
  connect(csv, &QPushButton::clicked, this, [this] { export_csv("datasets"); });
  filters->addWidget(csv);
  layout->addLayout(filters);
  dataset_summary_ = new QLabel(page);
  layout->addWidget(dataset_summary_);
  dataset_table_ = make_table(page, {QStringLiteral("dataset"), QStringLiteral("path"),
                                     QStringLiteral("total"), QStringLiteral("pass"),
                                     QStringLiteral("review"), QStringLiteral("excluded"),
                                     QStringLiteral("updated")});
  layout->addWidget(dataset_table_, 1);
  return page;
}

void TelemetryWidget::set_api(ApiClient* api) {
  api_ = api;
  if (agent_traces_tab_) agent_traces_tab_->set_api(api);
}

void TelemetryWidget::set_navigate(
    std::function<void(const rp::dashboard::NavigationRequest&)> nav) {
  navigate_ = std::move(nav);
}

void TelemetryWidget::set_snapshot(const Snapshot& snapshot) {
  snapshot_ = snapshot;
  loaded_ = true;
  render();
}

void TelemetryWidget::reload() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  status_strip_->set_loading(QStringLiteral("Refreshing telemetry…"));
  auto get = [this](const QString& path, void (*parse)(const json_lite::Value&, Snapshot&)) {
    // Given `this` as its owner, a reply that comes back after the screen is gone is dropped.
    api_->get_json(path, this, [this, path, parse](const ApiResponse& resp) {
      if (!resp.ok) {
        error_label_->setText(path + QStringLiteral(": ") +
                              (resp.error.isEmpty() ? QStringLiteral("unreachable") : resp.error));
        return;
      }
      json_lite::Value root;
      const std::string text = resp.json.toJson(QJsonDocument::Compact).toStdString();
      if (!json_lite::parse(text, root)) {
        error_label_->setText(path + QStringLiteral(": bad JSON"));
        return;
      }
      parse(root, snapshot_);
      error_label_->clear();
      render();
    });
  };
  get(QStringLiteral("/bus/feed"), &parse_bus_feed);
  get(QStringLiteral("/research/gpu-usage"), &parse_gpu_usage);
  get(QStringLiteral("/research/runs/jobs"), &parse_jobs);
  get(QStringLiteral("/bench-review/trends?metric=composite_score&split=both"), &parse_bench_trends);
  get(QStringLiteral("/hpo/studies"), &parse_studies);
  get(QStringLiteral("/workbench/runs"), &parse_workbench_runs);
  get(QStringLiteral("/playtests/sessions"), &parse_playtests);
  get(QStringLiteral("/research/datasets"), &parse_datasets);
  if (agent_traces_tab_ && tabs_ && tabs_->currentWidget() == agent_traces_tab_) {
    agent_traces_tab_->reload();
  } else if (agent_traces_tab_ && !agent_traces_tab_->pinned_agents().empty()) {
    agent_traces_tab_->reload_watch_sessions();
  }
  QTimer::singleShot(200, this, [this] {
    status_strip_->settle();
    if (api_) {
      load_study_detail();
      load_run_metrics();
    }
  });
#else
  status_strip_->settle();
#endif
}

void TelemetryWidget::load_study_detail() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_ || !study_combo_ || study_combo_->count() == 0) return;
  const QString name = study_combo_->currentData().toString();
  if (name.isEmpty()) return;
  const QString path = QStringLiteral("/hpo/studies/") +
                       QString::fromLatin1(QUrl::toPercentEncoding(name));
  api_->get_json(path, this, [this](const ApiResponse& resp) {
    if (!resp.ok) return;
    json_lite::Value root;
    if (!json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) return;
    parse_hpo_detail(root, snapshot_);
    render_hpo();
  });
#endif
}

void TelemetryWidget::load_run_metrics() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_ || !run_combo_ || run_combo_->count() == 0) return;
  const QString id = run_combo_->currentData().toString();
  if (!id.isEmpty()) {
    api_->get_json(QStringLiteral("/workbench/runs/") + id + QStringLiteral("/metrics"), this,
                   [this](const ApiResponse& resp) {
                     if (!resp.ok) return;
                     json_lite::Value root;
                     if (!json_lite::parse(
                             resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) {
                       return;
                     }
                     parse_workbench_metrics(root, snapshot_);
                     render_training();
                   });
  }
  const QString other = compare_combo_ ? compare_combo_->currentData().toString() : QString();
  if (!other.isEmpty()) {
    api_->get_json(QStringLiteral("/workbench/runs/") + other + QStringLiteral("/metrics"), this,
                   [this](const ApiResponse& resp) {
                     if (!resp.ok) return;
                     json_lite::Value root;
                     if (!json_lite::parse(
                             resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) {
                       return;
                     }
                     Snapshot tmp;
                     parse_workbench_metrics(root, tmp);
                     snapshot_.compare_metrics = std::move(tmp.metrics);
                     render_training();
                   });
  }
#endif
}

}  // namespace rp::dashboard::telemetry
