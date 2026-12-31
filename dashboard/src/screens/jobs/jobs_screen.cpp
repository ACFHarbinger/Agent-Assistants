#include "jobs_screen.hpp"

#include <QAbstractItemView>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFont>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QPixmap>
#include <QRandomGenerator>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSplitter>
#include <QVBoxLayout>

#include <algorithm>

#include "core/json/json_lite.hpp"
#include "screens/extract/player/flow_layout.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard::jobs {

JobQueueWidget::JobQueueWidget(QWidget* parent) : QWidget(parent) {
  build_ui();
  refresh_list();
  refresh_selected_panel();
}

void JobQueueWidget::build_ui() {
  auto* outer = new QVBoxLayout(this);
  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  outer->insertWidget(0, status_strip_);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this] { reload(); });
  ui::theme_gaps(this, outer, "space_sm", {"space_md"});

  auto* top = new QHBoxLayout();
  auto* subtitle = new QLabel("Queue ComfyUI jobs, attach PNGs, crop/rotate, rate, and Keep/Reject", this);
  subtitle->setObjectName("mutedLabel");
  subtitle->setWordWrap(true);
  top->addWidget(subtitle, 1);
  auto* reload_btn = new QPushButton("Reload", this);
  reload_btn->setToolTip(QStringLiteral("Reload the job queue (F5)"));
  top->addWidget(reload_btn);
  outer->addLayout(top);

  feedback_label_ = new QLabel(this);
  feedback_label_->setWordWrap(true);
  feedback_label_->hide();
  outer->addWidget(feedback_label_);

  splitter_ = new QSplitter(Qt::Horizontal, this);
  auto* split = splitter_;

  // 1. Left column: Queue new job.
  auto* left_box = new QGroupBox("Queue job", split);
  auto* lf = new QVBoxLayout(left_box);
  auto* form = new QFormLayout();
  form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
  workflow_combo_ = new QComboBox(left_box);
  workflow_combo_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  workflow_combo_->setMinimumContentsLength(18);
  workflow_combo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  asset_edit_ = new QLineEdit(left_box);
  asset_edit_->setPlaceholderText("card.advance.art");

  auto* seed_row = new QHBoxLayout();
  seed_spin_ = new QSpinBox(left_box);
  seed_spin_->setRange(0, 2147483647);
  seed_spin_->setValue(1);
  auto* rand_btn = new QPushButton("Randomize", left_box);
  seed_row->addWidget(seed_spin_, 1);
  seed_row->addWidget(rand_btn);

  prompt_edit_ = new QPlainTextEdit(left_box);
  prompt_edit_->setPlaceholderText("masterpiece, anime style, cel shaded…");
  prompt_edit_->setMaximumHeight(120);

  form->addRow("Workflow", workflow_combo_);
  form->addRow("Asset id", asset_edit_);
  form->addRow("Seed", seed_row);
  form->addRow("Prompt", prompt_edit_);
  lf->addLayout(form);

  queue_btn_ = new QPushButton("Queue job", left_box);
  lf->addWidget(queue_btn_);
  lf->addStretch(1);

  // 2. Middle column: Jobs list + filters.
  auto* mid_box = new QGroupBox("Jobs", split);
  auto* ml = new QVBoxLayout(mid_box);
  auto* filter_row = new extract::FlowLayout(nullptr, 6, 4);  // wraps when the column is narrow
  ui::theme_flow_gaps(mid_box, filter_row, "space_sm", "space_xs");
  jobs_count_label_ = new QLabel(QString::fromStdString(format_showing_count(0, 0)), mid_box);
  jobs_count_label_->setObjectName(QStringLiteral("mutedLabel"));
  filter_combo_ = new QComboBox(mid_box);
  filter_combo_->addItem("All", static_cast<int>(JobFilter::All));
  filter_combo_->addItem("Pending", static_cast<int>(JobFilter::Pending));
  filter_combo_->addItem("Kept", static_cast<int>(JobFilter::Kept));
  filter_combo_->addItem("Rejected", static_cast<int>(JobFilter::Rejected));
  filter_combo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  filter_combo_->setMinimumContentsLength(8);
  sort_combo_ = new QComboBox(mid_box);
  sort_combo_->addItem("Newest", "newest");
  sort_combo_->addItem("Oldest", "oldest");
  sort_combo_->addItem("Rating (high)", "rating_desc");
  sort_combo_->addItem("Title (A–Z)", "title_asc");
  sort_combo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  sort_combo_->setMinimumContentsLength(10);
  filter_row->addWidget(filter_combo_);
  filter_row->addWidget(sort_combo_);
  filter_row->add_stretch_marker();
  filter_row->addWidget(jobs_count_label_);
  ml->addLayout(filter_row);

  search_edit_ = new QLineEdit(mid_box);
  search_edit_->setPlaceholderText("Filter jobs by asset id, workflow, or hash…");
  search_edit_->setClearButtonEnabled(true);
  ml->addWidget(search_edit_);

  jobs_list_ = new QListWidget(mid_box);
  jobs_list_->setTextElideMode(Qt::ElideRight);
  jobs_list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  jobs_list_->setToolTip(QStringLiteral("j and k, or Up and Down, move the selection. F5 reloads."));
  ml->addWidget(jobs_list_, 1);

  // 3. Right column: Selected job detail & actions.
  auto* right_scroll = new QScrollArea(split);
  right_scroll->setMinimumWidth(220);
  right_scroll->setFrameShape(QFrame::NoFrame);
  right_scroll->setWidgetResizable(true);
  auto* right_box = new QGroupBox("Selected", right_scroll);
  auto* rl = new QVBoxLayout(right_box);

  empty_detail_label_ = new QLabel(
      "Select a job from the list to attach a PNG, crop, rate, or record a decision.", right_box);
  empty_detail_label_->setWordWrap(true);
  empty_detail_label_->setObjectName("mutedLabel");
  rl->addWidget(empty_detail_label_);

  detail_panel_ = new QWidget(right_box);
  auto* dl = new QVBoxLayout(detail_panel_);
  ui::theme_gaps(detail_panel_, dl, "space_sm", {"0"});

  selected_header_ = new QLabel(detail_panel_);
  selected_header_->setWordWrap(true);
  selected_meta_ = new QLabel(detail_panel_);
  selected_meta_->setObjectName(QStringLiteral("mutedLabel"));
  selected_meta_->setWordWrap(true);
  {
    QFont meta_font = selected_meta_->font();
    meta_font.setPixelSize(11);
    selected_meta_->setFont(meta_font);
  }
  preview_label_ = new QLabel(detail_panel_);
  preview_label_->setAlignment(Qt::AlignCenter);
  preview_label_->setMinimumHeight(140);
  preview_label_->setStyleSheet("background: #0d1017; border: 1px solid #2c3446;");
  preview_label_->hide();

  upload_btn_ = new QPushButton("Attach PNG…", detail_panel_);

  auto* crop_row = new QHBoxLayout();
  crop_x_ = new QLineEdit(detail_panel_); crop_x_->setPlaceholderText("x");
  crop_y_ = new QLineEdit(detail_panel_); crop_y_->setPlaceholderText("y");
  crop_w_ = new QLineEdit(detail_panel_); crop_w_->setPlaceholderText("w");
  crop_h_ = new QLineEdit(detail_panel_); crop_h_->setPlaceholderText("h");
  crop_row->addWidget(crop_x_);
  crop_row->addWidget(crop_y_);
  crop_row->addWidget(crop_w_);
  crop_row->addWidget(crop_h_);

  rotate_combo_ = new QComboBox(detail_panel_);
  rotate_combo_->addItem("No rotation", -1);
  rotate_combo_->addItem("0", 0);
  rotate_combo_->addItem("90", 90);
  rotate_combo_->addItem("180", 180);
  rotate_combo_->addItem("270", 270);

  auto* edit_row = new QHBoxLayout();
  auto* apply_edit_btn = new QPushButton("Apply edit", detail_panel_);
  auto* undo_btn = new QPushButton("Undo", detail_panel_);
  edit_row->addWidget(apply_edit_btn);
  edit_row->addWidget(undo_btn);

  auto* rate_row = new QHBoxLayout();
  rate_row->addWidget(new QLabel("Overseer rating (1-5):", detail_panel_));
  rating_spin_ = new QSpinBox(detail_panel_);
  rating_spin_->setRange(1, 5);
  rating_spin_->setValue(3);
  rate_row->addWidget(rating_spin_);
  rate_row->addStretch(1);

  note_edit_ = new QPlainTextEdit(detail_panel_);
  note_edit_->setPlaceholderText("Note");
  note_edit_->setMaximumHeight(72);

  auto* decision_row = new QHBoxLayout();
  keep_btn_ = new QPushButton("Keep", detail_panel_);
  reject_btn_ = new QPushButton("Reject", detail_panel_);
  probe_btn_ = new QPushButton("Probe ComfyUI", detail_panel_);
  decision_row->addWidget(keep_btn_);
  decision_row->addWidget(reject_btn_);
  decision_row->addWidget(probe_btn_);

  comfy_output_ = new QLabel(detail_panel_);
  comfy_output_->setWordWrap(true);
  comfy_output_->setObjectName("mutedLabel");
  {
    QFont mono = comfy_output_->font();
    mono.setFamily("monospace");
    comfy_output_->setFont(mono);
  }

  dl->addWidget(selected_header_);
  dl->addWidget(selected_meta_);
  dl->addWidget(preview_label_);
  dl->addWidget(upload_btn_);
  dl->addLayout(crop_row);
  dl->addWidget(rotate_combo_);
  dl->addLayout(edit_row);
  dl->addLayout(rate_row);
  dl->addWidget(note_edit_);
  dl->addLayout(decision_row);
  dl->addWidget(comfy_output_);
  dl->addStretch(1);

  rl->addWidget(detail_panel_);
  right_scroll->setWidget(right_box);

  split->setChildrenCollapsible(true);
  split->setStretchFactor(0, 1);
  split->setStretchFactor(1, 1);
  split->setStretchFactor(2, 2);
  rp::dashboard::common::LayoutStore::bind_splitter("jobs", "main", split, kColumnWidths);
  outer->addWidget(split, 1);

  // Bottom: Tabbed Unified 4-Source Queue + Workbench L2 Runs.
  bottom_tabs_ = new QTabWidget(this);

  // Tab 0: Unified Read-Only Job List across all 4 sources.
  auto* unified_tab = new QWidget(bottom_tabs_);
  auto* unified_l = new QVBoxLayout(unified_tab);
  ui::theme_gaps(unified_tab, unified_l, "space_sm");

  auto* unified_bar = new QHBoxLayout();
  unified_provider_combo_ = new QComboBox(unified_tab);
  unified_provider_combo_->addItem("All providers", "all");
  unified_provider_combo_->addItem("artlab", "artlab");
  unified_provider_combo_->addItem("pipeline", "pipeline");
  unified_provider_combo_->addItem("workbench", "workbench");
  unified_provider_combo_->addItem("research", "research");

  unified_state_combo_ = new QComboBox(unified_tab);
  unified_state_combo_->addItem("All states", "all");
  unified_state_combo_->addItem("Active", "active");
  unified_state_combo_->addItem("waiting_for_history", "waiting_for_history");
  unified_state_combo_->addItem("done", "done");
  unified_state_combo_->addItem("failed / lost", "failed_lost");

  unified_status_label_ = new QLabel(
      QStringLiteral("Sources: artlab 0 · pipeline 0 · workbench 0 · research 0"), unified_tab);
  unified_status_label_->setObjectName(QStringLiteral("mutedLabel"));
  unified_status_label_->setWordWrap(true);

  unified_estimate_label_ = new QLabel(
      QStringLiteral("Pre-GPU estimate: hidden (<5 peak runs)"), unified_tab);
  unified_estimate_label_->setObjectName(QStringLiteral("mutedLabel"));
  unified_estimate_label_->setWordWrap(true);

  unified_bar->addWidget(unified_provider_combo_);
  unified_bar->addWidget(unified_state_combo_);
  unified_bar->addWidget(unified_status_label_, 1);
  unified_bar->addWidget(unified_estimate_label_);
  unified_l->addLayout(unified_bar);

  unified_table_ = new QTableWidget(0, 6, unified_tab);
  unified_table_->setHorizontalHeaderLabels(
      {"Provider", "Native ID", "Title / Kind", "State (Native)", "GPU / Estimate", "Actions"});
  unified_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  unified_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  unified_table_->setSelectionMode(QAbstractItemView::SingleSelection);
  unified_table_->verticalHeader()->setVisible(false);
  unified_table_->horizontalHeader()->setStretchLastSection(true);
  unified_table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
  unified_table_->setMaximumHeight(165);
  unified_l->addWidget(unified_table_);
  bottom_tabs_->addTab(unified_tab, QStringLiteral("Unified Queue (4 Sources)"));

  // Tab 1: Workbench L2 Runs monitor (solver, comfyui, train, finetune).
  auto* wb_box = new QWidget(bottom_tabs_);
  auto* wb_l = new QVBoxLayout(wb_box);
  ui::theme_gaps(wb_box, wb_l, "space_sm");
  auto* wb_bar = new QHBoxLayout();
  wb_kind_combo_ = new QComboBox(wb_box);
  wb_kind_combo_->addItems({"solver", "comfyui", "train", "finetune"});
  wb_name_edit_ = new QLineEdit(wb_box);
  wb_name_edit_->setPlaceholderText("run-name");
  wb_name_edit_->setText("solver-run");
  wb_name_edit_->setMinimumWidth(72);
  wb_name_edit_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
  wb_gpu_check_ = new QCheckBox("GPU", wb_box);
  wb_gpu_check_->setChecked(false);
  wb_slot_spin_ = new QSpinBox(wb_box);
  wb_slot_spin_->setRange(0, 7);
  wb_slot_spin_->setPrefix("slot ");
  wb_dry_run_check_ = new QCheckBox("Dry-run", wb_box);
  wb_dry_run_check_->setChecked(true);
  auto* wb_launch_btn = new QPushButton("Launch", wb_box);
  auto* wb_stop_btn = new QPushButton("Stop", wb_box);
  auto* wb_refresh_btn = new QPushButton("Refresh", wb_box);
  wb_bar->addWidget(wb_kind_combo_);
  wb_bar->addWidget(wb_name_edit_, 1);
  wb_bar->addWidget(wb_gpu_check_);
  wb_bar->addWidget(wb_slot_spin_);
  wb_bar->addWidget(wb_dry_run_check_);
  wb_bar->addWidget(wb_launch_btn);
  wb_bar->addWidget(wb_stop_btn);
  wb_bar->addWidget(wb_refresh_btn);
  wb_l->addLayout(wb_bar);

  auto* wb_body = new QHBoxLayout();
  wb_runs_list_ = new QListWidget(wb_box);
  wb_runs_list_->setMaximumHeight(130);
  wb_body->addWidget(wb_runs_list_, 1);

  auto* wb_tabs = new QTabWidget(wb_box);
  wb_tabs->setMaximumHeight(140);
  wb_logs_view_ = new QPlainTextEdit(wb_tabs);
  wb_logs_view_->setReadOnly(true);
  wb_metrics_list_ = new QListWidget(wb_tabs);
  wb_ckpts_list_ = new QListWidget(wb_tabs);
  wb_tabs->addTab(wb_logs_view_, "Logs");
  wb_tabs->addTab(wb_metrics_list_, "Metrics");
  wb_tabs->addTab(wb_ckpts_list_, "Checkpoints");
  wb_body->addWidget(wb_tabs, 2);
  wb_l->addLayout(wb_body);
  bottom_tabs_->addTab(wb_box, QStringLiteral("Workbench L2 Runs"));
  outer->addWidget(bottom_tabs_);

  connect(unified_provider_combo_, &QComboBox::currentIndexChanged, this,
          [this](int) { refresh_unified_table(); });
  connect(unified_state_combo_, &QComboBox::currentIndexChanged, this,
          [this](int) { refresh_unified_table(); });

  wb_poll_timer_ = new QTimer(this);
  wb_poll_timer_->setInterval(1500);
  connect(wb_poll_timer_, &QTimer::timeout, this,
          [this]() { poll_selected_workbench_job(false); });
  connect(wb_launch_btn, &QPushButton::clicked, this, &JobQueueWidget::launch_workbench_job);
  connect(wb_stop_btn, &QPushButton::clicked, this, &JobQueueWidget::stop_selected_workbench_job);
  connect(wb_refresh_btn, &QPushButton::clicked, this, &JobQueueWidget::load_workbench_jobs);
  connect(wb_runs_list_, &QListWidget::currentRowChanged, this, [this](int row) {
    if (row < 0 || row >= static_cast<int>(wb_jobs_.size())) return;
    selected_wb_id_ = wb_jobs_[static_cast<size_t>(row)].id;
    poll_selected_workbench_job(true);
  });

  restoring_layout_ = true;
  {
    using rp::dashboard::common::LayoutStore;
    const int saved_f = LayoutStore::load_filter_int("jobs", "status", static_cast<int>(JobFilter::All));
    if (int idx = filter_combo_->findData(saved_f); idx >= 0) {
      filter_combo_->setCurrentIndex(idx);
      filter_ = static_cast<JobFilter>(saved_f);
    }
    search_edit_->setText(LayoutStore::load_filter_string("jobs", "search", ""));
    const QString saved_sort = LayoutStore::load_sort_string("jobs", "order", "newest");
    if (int idx = sort_combo_->findData(saved_sort); idx >= 0) {
      sort_combo_->setCurrentIndex(idx);
    }
  }
  restoring_layout_ = false;

  // Wiring.
  connect(reload_btn, &QPushButton::clicked, this, &JobQueueWidget::reload);
  connect(rand_btn, &QPushButton::clicked, this, [this]() {
    seed_spin_->setValue(static_cast<int>(QRandomGenerator::global()->bounded(100000000, 999999999)));
  });
  connect(queue_btn_, &QPushButton::clicked, this, &JobQueueWidget::queue_job);
  connect(filter_combo_, &QComboBox::currentIndexChanged, this, [this](int idx) {
    filter_ = static_cast<JobFilter>(filter_combo_->itemData(idx).toInt());
    if (!restoring_layout_) {
      rp::dashboard::common::LayoutStore::save_filter_int("jobs", "status", static_cast<int>(filter_));
    }
    refresh_list();
  });
  connect(sort_combo_, &QComboBox::currentIndexChanged, this, [this](int) {
    if (!restoring_layout_) {
      rp::dashboard::common::LayoutStore::save_sort_string("jobs", "order",
                                                           sort_combo_->currentData().toString());
    }
    refresh_list();
  });
  connect(search_edit_, &QLineEdit::textChanged, this, [this](const QString& text) {
    if (!restoring_layout_) {
      rp::dashboard::common::LayoutStore::save_filter_string("jobs", "search", text);
    }
    refresh_list();
    refresh_unified_table();
  });
  connect(jobs_list_, &QListWidget::currentRowChanged, this, [this](int row) {
    if (row < 0) return;
    QListWidgetItem* item = jobs_list_->item(row);
    if (!item) return;
    select_job(item->data(Qt::UserRole).toString().toStdString());
  });
  connect(upload_btn_, &QPushButton::clicked, this, &JobQueueWidget::upload_png_file);
  connect(apply_edit_btn, &QPushButton::clicked, this, &JobQueueWidget::apply_edit);
  connect(undo_btn, &QPushButton::clicked, this, &JobQueueWidget::undo_edit);
  connect(keep_btn_, &QPushButton::clicked, this, &JobQueueWidget::keep_selected);
  connect(reject_btn_, &QPushButton::clicked, this, &JobQueueWidget::reject_selected);
  connect(probe_btn_, &QPushButton::clicked, this, &JobQueueWidget::probe_comfy);

  // F5 is delivered here when this widget is shown on its own. Inside the
  // dashboard shell the window shortcut calls reload() and consumes the key,
  // so a second QShortcut would make that shell binding ambiguous.
  installEventFilter(this);
  const auto watched = findChildren<QWidget*>();
  for (QWidget* child : watched) child->installEventFilter(this);
}

void JobQueueWidget::set_status_callback(std::function<void(const std::string&)> cb) {
  status_cb_ = std::move(cb);
}

void JobQueueWidget::set_feedback(const QString& msg, bool is_error) {
  feedback_label_->setText(msg);
  feedback_label_->setStyleSheet(is_error ? "color: #eb3b5a;" : "color: #26de81;");
  feedback_label_->setVisible(!msg.isEmpty());
  if (is_error) emit error_occurred(msg);
  else if (status_cb_ && !msg.isEmpty()) status_cb_(msg.toStdString());
}

void JobQueueWidget::set_workflows(const std::vector<std::string>& workflows) {
  workflows_ = workflows;
  const QString prev = workflow_combo_->currentText();
  workflow_combo_->clear();
  for (const auto& wf : workflows_) {
    workflow_combo_->addItem(QString::fromStdString(wf));
  }
  const int idx = workflow_combo_->findText(prev);
  if (idx >= 0) workflow_combo_->setCurrentIndex(idx);
  emit workflows_loaded(static_cast<int>(workflows_.size()));
}

void JobQueueWidget::set_jobs(const std::vector<JobRecord>& jobs) {
  jobs_ = jobs;
  src_artlab_ = unified_from_artlab(jobs_);
  refresh_list();
  refresh_selected_panel();
  rebuild_unified_jobs();
  emit jobs_loaded(static_cast<int>(jobs_.size()));
}

void JobQueueWidget::select_job(const std::string& job_id) {
  selected_id_ = job_id;
  refresh_selected_panel();
  load_selected_image();
}

const JobRecord* JobQueueWidget::find_selected() const {
  for (const auto& j : jobs_) {
    if (j.id == selected_id_) return &j;
  }
  return nullptr;
}

QSize JobQueueWidget::minimumSizeHint() const {
  QSize hint = QWidget::minimumSizeHint();
  if (hint.width() > 1080) hint.setWidth(1080);
  return hint;
}

void JobQueueWidget::move_job_selection(int delta) {
  if (!jobs_list_ || jobs_list_->count() == 0 || delta == 0) return;
  int row = jobs_list_->currentRow();
  if (row < 0) {
    row = delta > 0 ? 0 : jobs_list_->count() - 1;
  } else {
    row = std::clamp(row + delta, 0, jobs_list_->count() - 1);
  }
  jobs_list_->setCurrentRow(row);
}

JobQueueScreen::JobQueueScreen(QWidget* parent) : widget_(new JobQueueWidget(parent)) {}

rp::dashboard::ScreenDescriptor JobQueueScreen::descriptor() const {
  return {"jobs", "Job Queue", "Art Review",
          "Art jobs, PNG edits, overseer rating, Keep/Reject decisions, and ComfyUI probe"};
}

void JobQueueScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  widget_->set_api_client(ctx.api);
  if (ctx.set_status) {
    widget_->set_status_callback(ctx.set_status);
  }
}

void JobQueueScreen::on_activated(const rp::dashboard::NavigationRequest&) { widget_->reload(); }

std::vector<rp::dashboard::ScreenCommand> JobQueueScreen::commands() {
  if (!widget_) return {};
  return {
      {"jobs.reload", "Reload Job Queue", "Job Queue", "F5", "refresh jobs queue art",
       [this]() { if (widget_) widget_->reload(); }},
      {"jobs.probe_comfy", "Probe ComfyUI for Selected Job", "Job Queue", "", "comfyui probe",
       [this]() { if (widget_) widget_->probe_comfy_now(); }},
  };
}

void JobQueueScreen::on_layout_reset() {
  if (widget_) widget_->reset_layout_state();
}

}  // namespace rp::dashboard::jobs
