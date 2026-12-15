#include "research_runs_panel.hpp"

#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QFont>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QUrl>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include "ui/frame/layout_store.hpp"
#include "ui/frame/screen_status_strip.hpp"
#include "research_insights_panels.hpp"
#include "research_net.hpp"
#include "research_runs_panel_detail.hpp"





namespace rp::dashboard::research {
using namespace detail_research_runs_panel;


void RunsPanel::build_ui() {
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  root->setSpacing(6);
  status_strip_ = new common::ScreenStatusStrip(this);
  root->addWidget(status_strip_);
  connect(status_strip_, &common::ScreenStatusStrip::retry_clicked, this, &RunsPanel::reload);

  splitter_ = new QSplitter(Qt::Horizontal, this);
  root->addWidget(splitter_, 1);

  // --- left: run list + job, lineage, leaderboard, queue ---------------------
  side_tabs_ = new QTabWidget(splitter_);
  side_tabs_->setObjectName("researchRunsSideTabs");
  side_tabs_->setDocumentMode(true);
  auto* left = new QWidget(side_tabs_);
  auto* lv = new QVBoxLayout(left);
  lv->setContentsMargins(0, 0, 0, 0);
  auto* filters = new QHBoxLayout();
  search_ = new QLineEdit(left);
  search_->setPlaceholderText(tr("Search runs (name, change, base)…"));
  search_->setClearButtonEnabled(true);
  agent_ = new QComboBox(left);
  agent_->addItem(tr("All agents"), QString());
  sig_filter_ = new QComboBox(left);
  sig_filter_->setObjectName("researchRunSigFilter");
  sig_filter_->addItem(tr("Any noise label"), QString());
  for (const auto& choice : sig_filter_choices()) {
    sig_filter_->addItem(choice == "(none)" ? tr("(not analysed)") : qs(choice), qs(choice));
  }
  sig_filter_->setToolTip(tr("real = the delta clears the noise floor · noise = inside it · "
                             "mixed = one split of each · not analysed = no significance.json"));
  filters->addWidget(search_, 1);
  filters->addWidget(agent_);
  filters->addWidget(sig_filter_);
  lv->addLayout(filters);

  run_table_ = new QTableWidget(left);
  run_table_->setObjectName("researchRunTable");
  run_table_->setColumnCount(10);
  run_table_->setHorizontalHeaderLabels({tr("Name"), tr("Agent"), tr("Change"), tr("DEV"), tr("EVAL"), tr("Imgs"),
                                         tr("T1"), QString(), tr("Noise"), tr("Slot")});
  run_table_->horizontalHeaderItem(NoiseColumn)->setToolTip(
      tr("Is the delta outside the noise floor? real / noise / mixed (significance.json)"));
  run_table_->horizontalHeaderItem(SlotColumn)->setToolTip(
      tr("GPU slot the run rendered on. ⚠ = its base came from another slot and was not rebased"));
  run_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  run_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  run_table_->setSelectionMode(QAbstractItemView::SingleSelection);
  run_table_->verticalHeader()->hide();
  run_table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
  run_table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
  run_table_->setColumnWidth(0, 170);
  run_table_->setColumnWidth(1, 60);
  run_table_->setColumnWidth(3, 120);
  run_table_->setColumnWidth(4, 120);
  run_table_->setColumnWidth(5, 40);
  run_table_->setColumnWidth(6, 50);
  run_table_->setColumnWidth(7, 28);
  run_table_->setColumnWidth(NoiseColumn, 56);
  run_table_->setColumnWidth(SlotColumn, 74);
  // Shown order: Name, Noise, DEV, EVAL, Slot, then the rest, so the verdict on the
  // numbers sits next to them in a narrow pane. The logical columns keep their numbers.
  run_table_->horizontalHeader()->moveSection(NoiseColumn, 1);
  run_table_->horizontalHeader()->moveSection(run_table_->horizontalHeader()->visualIndex(3), 2);
  run_table_->horizontalHeader()->moveSection(run_table_->horizontalHeader()->visualIndex(4), 3);
  run_table_->horizontalHeader()->moveSection(run_table_->horizontalHeader()->visualIndex(SlotColumn), 4);
  run_table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Interactive);
  run_table_->setColumnWidth(2, 220);
  run_table_->horizontalHeader()->setStretchLastSection(false);
  lv->addWidget(run_table_, 1);

  auto* bottom = new QHBoxLayout();
  count_label_ = new QLabel(left);
  count_label_->setStyleSheet("color: #8f9bb3;");
  bottom->addWidget(count_label_, 1);
  launch_button_ = new QPushButton(tr("Launch experiment…"), left);
  launch_button_->setObjectName("researchLaunchButton");
  bottom->addWidget(launch_button_);
  lv->addLayout(bottom);

  job_box_ = new QGroupBox(tr("Experiment job"), left);
  auto* jv = new QVBoxLayout(job_box_);
  job_status_ = new QLabel(job_box_);
  job_status_->setWordWrap(true);
  job_status_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  jv->addWidget(job_status_);
  job_log_ = new QPlainTextEdit(job_box_);
  job_log_->setReadOnly(true);
  job_log_->setMaximumHeight(130);
  QFont mono("monospace");
  mono.setStyleHint(QFont::Monospace);
  job_log_->setFont(mono);
  jv->addWidget(job_log_);
  job_cancel_ = new QPushButton(tr("Cancel job"), job_box_);
  jv->addWidget(job_cancel_, 0, Qt::AlignRight);
  job_box_->hide();
  lv->addWidget(job_box_);
  job_timer_ = new QTimer(this);
  job_timer_->setInterval(1500);
  connect(job_timer_, &QTimer::timeout, this, &RunsPanel::poll_job);
  connect(job_cancel_, &QPushButton::clicked, this, &RunsPanel::cancel_job);

  side_tabs_->addTab(left, tr("Runs"));
  lineage_ = new LineageView(side_tabs_);
  side_tabs_->addTab(lineage_, tr("Lineage"));
  leaderboard_ = new LeaderboardView(side_tabs_);
  side_tabs_->addTab(leaderboard_, tr("Leaderboard"));
  queue_ = new QueueWatcher(client_, side_tabs_);
  side_tabs_->addTab(queue_, tr("Queue"));
  connect(lineage_, &LineageView::run_activated, this, [this](const QString& run) { select_run(run); });
  connect(leaderboard_, &LeaderboardView::run_activated, this, [this](const QString& run) { select_run(run); });
  connect(queue_, &QueueWatcher::run_activated, this, [this](const QString& run) { select_run(run); });
  connect(queue_, &QueueWatcher::job_cancelled, this, [this](const QString& id) {
    if (id.toStdString() == job_.id) poll_job();
  });
  connect(side_tabs_, &QTabWidget::currentChanged, this, [this](int index) {
    // The tree and the leaderboard want room; widen the side pane once if it is narrow.
    if (index != ListView && index != QueueSide) {
      const QList<int> sizes = splitter_->sizes();
      const int total = sizes.value(0) + sizes.value(1);
      if (sizes.size() == 2 && sizes[0] < 640 && total > 1200) splitter_->setSizes({640, total - 640});
    }
    common::LayoutStore::save_filter_string(kScreenId, "runs_side_view", QString::number(index));
  });

  // --- right: detail ----------------------------------------------------------
  // The header row (title, compare, graph, journal) stays above the scroll area so
  // its buttons remain reachable when the image grid is wider than the pane.
  auto* right = new QWidget(splitter_);
  auto* rv = new QVBoxLayout(right);
  rv->setContentsMargins(0, 0, 0, 0);
  rv->setSpacing(2);
  auto* head_host = new QWidget(right);
  rv->addWidget(head_host);
  detail_scroll_ = new QScrollArea(right);
  detail_scroll_->setWidgetResizable(true);
  rv->addWidget(detail_scroll_, 1);
  auto* detail = new QWidget(detail_scroll_);
  auto* dv = new QVBoxLayout(detail);
  detail_empty_ = new QLabel(tr("Select a run to see its images and scores."), detail);
  detail_empty_->setStyleSheet("color: #8f9bb3;");
  dv->addWidget(detail_empty_);
  auto* head = new QHBoxLayout(head_host);
  head->setContentsMargins(9, 4, 9, 0);
  title_ = new QLabel(detail);
  QFont tf = title_->font();
  tf.setPointSize(tf.pointSize() + 2);
  tf.setBold(true);
  title_->setFont(tf);
  title_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  // Long run names must not push the compare / graph / journal controls off screen.
  title_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  title_->setMinimumWidth(120);
  head->addWidget(title_, 1);
  head->addWidget(new QLabel(tr("Compare with"), detail));
  compare_combo_ = new QComboBox(detail);
  compare_combo_->setObjectName("researchCompareCombo");
  compare_combo_->setMinimumWidth(220);
  compare_combo_->addItem(tr("— base images —"), QString());
  head->addWidget(compare_combo_);
  graph_combo_ = new QComboBox(detail);
  graph_combo_->setObjectName("researchGraphCombo");
  graph_combo_->setToolTip(tr("The exact ComfyUI graph the runner sent for this shot and seed"));
  head->addWidget(graph_combo_);
  graph_btn_ = new QPushButton(tr("Open graph"), detail);
  graph_btn_->setObjectName("researchOpenGraph");
  head->addWidget(graph_btn_);
  connect(graph_btn_, &QPushButton::clicked, this, &RunsPanel::open_selected_graph);
  journal_btn_ = new QPushButton(tr("Add to journal…"), detail);
  journal_btn_->setObjectName("researchAddToJournal");
  journal_btn_->setToolTip(tr("Open the journal's Add result form prefilled from this run "
                              "(ID, base, shots, change, DEV/EVAL); you pick the verdict"));
  head->addWidget(journal_btn_);
  connect(journal_btn_, &QPushButton::clicked, this, &RunsPanel::request_add_to_journal);
  undo_t1_btn_ = new QPushButton(tr("Undo last T1 batch"), detail);
  undo_t1_btn_->setObjectName("researchUndoT1Batch");
  undo_t1_btn_->setToolTip(tr("Restore the T1 checks from the last shot+seed batch marked in this session"));
  undo_t1_btn_->setEnabled(false);
  undo_t1_btn_->hide();
  head->addWidget(undo_t1_btn_);
  connect(undo_t1_btn_, &QPushButton::clicked, this, &RunsPanel::undo_last_t1_batch);
  meta_ = new QLabel(detail);
  meta_->setWordWrap(true);
  meta_->setStyleSheet("color: #8f9bb3;");
  meta_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  dv->addWidget(meta_);
  notes_ = new QLabel(detail);
  notes_->setWordWrap(true);
  notes_->setStyleSheet(
      "color: #f39c12; border: 1px solid #f39c12; border-radius: 4px; padding: 6px;");
  notes_->hide();
  dv->addWidget(notes_);
  alerts_ = new QLabel(detail);
  alerts_->setObjectName("researchRunAlerts");
  alerts_->setWordWrap(true);
  alerts_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  alerts_->setStyleSheet(
      "color: #f39c12; font-weight: bold; border: 1px solid #f39c12; border-radius: 4px; padding: 6px;");
  alerts_->hide();
  dv->addWidget(alerts_);

  metrics_ = new QTableWidget(detail);
  metrics_->setObjectName("researchMetricsTable");
  metrics_->setColumnCount(6);
  metrics_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  metrics_->verticalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
  metrics_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
  metrics_->setMinimumHeight(190);
  metrics_->setMaximumHeight(230);
  dv->addWidget(metrics_);

  // Noise floor: is each delta real, and how wide is its interval over shots?
  sig_box_ = new QGroupBox(tr("Noise floor and significance"), detail);
  sig_box_->setObjectName("researchSigBox");
  auto* sv = new QVBoxLayout(sig_box_);
  sig_lines_ = new QLabel(sig_box_);
  sig_lines_->setObjectName("researchSigLines");
  sig_lines_->setWordWrap(true);
  sig_lines_->setTextFormat(Qt::RichText);
  sig_lines_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  sv->addWidget(sig_lines_);
  sig_table_ = new QTableWidget(sig_box_);
  sig_table_->setObjectName("researchSigTable");
  sig_table_->setColumnCount(4);
  sig_table_->setHorizontalHeaderLabels({tr("Δ DEV"), tr("DEV 95% CI"), tr("Δ EVAL"), tr("EVAL 95% CI")});
  sig_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  sig_table_->setSelectionMode(QAbstractItemView::NoSelection);
  sig_table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
  sig_table_->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
  sig_table_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  sig_table_->setToolTip(tr("Paired run − base per metric, with a bootstrap 95% interval over shots "
                            "(would it hold on other shots?). A split inside the noise floor is not coloured."));
  sv->addWidget(sig_table_);
  sig_footer_ = new QLabel(sig_box_);
  sig_footer_->setWordWrap(true);
  sig_footer_->setStyleSheet("color: #8f9bb3;");
  sig_footer_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  sv->addWidget(sig_footer_);
  sig_box_->hide();
  dv->addWidget(sig_box_);

  // Extra style diagnostics (exp.py --extra / score_extra.py).
  extra_box_ = new QGroupBox(tr("Diagnostics (extra style metrics)"), detail);
  extra_box_->setObjectName("researchExtraBox");
  auto* ev = new QVBoxLayout(extra_box_);
  extra_table_ = new QTableWidget(extra_box_);
  extra_table_->setObjectName("researchExtraTable");
  extra_table_->setColumnCount(7);
  extra_table_->setHorizontalHeaderLabels({tr("Better"), tr("DEV base"), tr("DEV run"), tr("Δ DEV"),
                                           tr("EVAL base"), tr("EVAL run"), tr("Δ EVAL")});
  extra_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  extra_table_->setSelectionMode(QAbstractItemView::NoSelection);
  extra_table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
  extra_table_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  ev->addWidget(extra_table_);
  extra_note_ = new QLabel(extra_box_);
  extra_note_->setWordWrap(true);
  extra_note_->setStyleSheet("color: #8f9bb3;");
  ev->addWidget(extra_note_);
  extra_box_->hide();
  dv->addWidget(extra_box_);

  grid_host_ = new QWidget(detail);
  grid_ = new QGridLayout(grid_host_);
  grid_->setContentsMargins(0, 0, 0, 0);
  grid_->setHorizontalSpacing(6);
  grid_->setVerticalSpacing(6);
  dv->addWidget(grid_host_);

  auto* cfg_toggle = new QToolButton(detail);
  cfg_toggle->setText(tr("Show config"));
  cfg_toggle->setCheckable(true);
  dv->addWidget(cfg_toggle, 0, Qt::AlignLeft);
  config_view_ = new QPlainTextEdit(detail);
  config_view_->setReadOnly(true);
  config_view_->setFont(mono);
  config_view_->setMinimumHeight(220);
  config_view_->hide();
  dv->addWidget(config_view_);
  connect(cfg_toggle, &QToolButton::toggled, this, [this, cfg_toggle](bool on) {
    config_view_->setVisible(on);
    cfg_toggle->setText(on ? tr("Hide config") : tr("Show config"));
  });
  dv->addStretch(1);
  detail_scroll_->setWidget(detail);

  splitter_->setStretchFactor(0, 0);
  splitter_->setStretchFactor(1, 1);
  common::LayoutStore::bind_splitter(kScreenId, "runs", splitter_, {430, 1100});

  connect(search_, &QLineEdit::textChanged, this, [this](const QString& t) {
    if (updating_) return;
    filter_.text = t.trimmed().toStdString();
    common::LayoutStore::save_filter_string(kScreenId, "runs_search", t);
    rebuild_run_table();
  });
  connect(agent_, &QComboBox::currentIndexChanged, this, [this](int) {
    if (updating_) return;
    filter_.agent = agent_->currentData().toString().toStdString();
    common::LayoutStore::save_filter_string(kScreenId, "runs_agent", qs(filter_.agent));
    rebuild_run_table();
  });
  connect(sig_filter_, &QComboBox::currentIndexChanged, this, [this](int) {
    if (updating_) return;
    filter_.sig = sig_filter_->currentData().toString().toStdString();
    common::LayoutStore::save_filter_string(kScreenId, "runs_sig", qs(filter_.sig));
    rebuild_run_table();
  });
  connect(run_table_, &QTableWidget::currentCellChanged, this, [this](int row, int, int, int) {
    if (updating_ || row < 0) return;
    auto* item = run_table_->item(row, 0);
    if (!item) return;
    const std::string name = item->data(kRoleName).toString().toStdString();
    if (name == selected_) return;
    selected_ = name;
    load_detail(name, false);
  });
  connect(compare_combo_, &QComboBox::currentIndexChanged, this, [this](int) {
    if (updating_) return;
    set_compare(compare_combo_->currentData().toString());
  });
  connect(launch_button_, &QPushButton::clicked, this, &RunsPanel::open_launch_dialog);

  {
    QSignalBlocker b(search_);
    filter_.text = common::LayoutStore::load_filter_string(kScreenId, "runs_search").toStdString();
    filter_.agent = common::LayoutStore::load_filter_string(kScreenId, "runs_agent").toStdString();
    search_->setText(qs(filter_.text));
    QSignalBlocker bs(sig_filter_);
    const int si = sig_filter_->findData(common::LayoutStore::load_filter_string(kScreenId, "runs_sig"));
    if (si > 0) {
      sig_filter_->setCurrentIndex(si);
      filter_.sig = sig_filter_->currentData().toString().toStdString();
    }
  }
  {
    bool ok = false;
    const int view = common::LayoutStore::load_filter_string(kScreenId, "runs_side_view").toInt(&ok);
    QSignalBlocker b(side_tabs_);
    if (ok && view >= 0 && view < side_tabs_->count()) side_tabs_->setCurrentIndex(view);
  }
  rebuild_detail();
}

void RunsPanel::show_side_view(SideView view) { side_tabs_->setCurrentIndex(static_cast<int>(view)); }

RunsPanel::SideView RunsPanel::side_view() const {
  return static_cast<SideView>(side_tabs_->currentIndex());
}

void RunsPanel::request_add_to_journal() {
  if (!has_detail_ || detail_.name.empty()) return;
  emit add_to_journal_requested(qs(detail_.name));
}

void RunsPanel::reload_lineage() {
  if (!client_) return;
  client_->get("/research/runs/lineage", this, [this](const HttpResult& r) {
    if (!r.ok) {
      lineage_->set_error(r.status == 404 ? tr("Lineage needs a newer control server (GET /research/runs/lineage).")
                                          : tr("Could not load lineage: %1").arg(r.error));
      return;
    }
    std::vector<LineageNode> nodes;
    std::string err;
    if (!parse_lineage_json(r.body_str(), nodes, &err)) {
      lineage_->set_error(tr("Lineage reply is malformed: %1").arg(qs(err)));
      return;
    }
    lineage_nodes_ = nodes;
    lineage_->set_nodes(nodes);
    leaderboard_->set_nodes(nodes);
    if (!selected_.empty()) lineage_->mark_selected(qs(selected_));
    emit lineage_loaded(static_cast<int>(nodes.size()));
  });
}

void RunsPanel::reset_layout_state() {
  splitter_->setSizes({430, 1100});
  set_filter(RunFilter{});
  show_side_view(ListView);
}

void RunsPanel::reload() {
  if (!client_) return;
  status_strip_->set_loading(tr("Loading experiment runs…"));
  client_->get("/research/runs", this, [this](const HttpResult& r) {
    if (!r.ok) {
      status_strip_->set_error(tr("Could not load runs: %1").arg(r.error));
      emit status_message(r.error);
      return;
    }
    std::vector<RunSummary> list;
    std::string err;
    if (!parse_runs_json(r.body_str(), list, nullptr, &err)) {
      status_strip_->set_error(tr("Run list is malformed: %1").arg(qs(err)));
      return;
    }
    set_runs(list);
  });
  fetch_jobs();
  reload_lineage();
}

void RunsPanel::fetch_jobs() {
  if (!client_ || job_timer_->isActive()) return;
  client_->get("/research/runs/jobs", this, [this](const HttpResult& r) {
    if (!r.ok) return;  // optional: older servers have no job route
    std::vector<LaunchJob> jobs;
    if (!parse_jobs_json(r.body_str(), jobs)) return;
    for (auto it = jobs.rbegin(); it != jobs.rend(); ++it) {
      if (!job_is_terminal(it->status)) {
        show_job(*it);
        return;
      }
    }
  });
}

}  // namespace rp::dashboard::research
