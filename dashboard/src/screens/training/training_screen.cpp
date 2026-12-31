// Qt 6 Widgets Training screen (#229).
#include "training_screen.hpp"
#include "ui/charts/run_curves.hpp"

#include <QApplication>
#include <QClipboard>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QUrl>
#include <QListWidgetItem>
#include <QScrollArea>
#include <QAbstractItemView>
#include <QVBoxLayout>

#include <filesystem>
#include <functional>
#include <utility>

namespace rp::dashboard::training {

TrainingWidget::TrainingWidget(QWidget* parent) : QWidget(parent) { build_ui(); }

QString TrainingWidget::dataset_dir() const { return dataset_edit_->text(); }

void TrainingWidget::reload() {
  status_strip_->set_loading(QStringLiteral("Loading the pinned training plan…"));
  ++in_flight_;
  get_json(QStringLiteral("/training"), [this](const QByteArray& body) {
    if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
    TrainingPlan parsed;
    if (!parse_training_plan_json(QString::fromUtf8(body).toStdString(), parsed)) {
      emit error_occurred(QStringLiteral("could not parse /training"));
      return;
    }
    plan_ = std::move(parsed);
    rebuild_plan_card();
    dataset_edit_->setText(QString::fromStdString(plan_.dataset_dir));
    load_browse(dataset_edit_->text());
    emit plan_loaded();
  });
  ++in_flight_;
  get_json(QStringLiteral("/training/networks"), [this](const QByteArray& body) {
    if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
    std::vector<NetworkVariant> parsed;
    if (!parse_networks_json(QString::fromUtf8(body).toStdString(), parsed)) {
      emit error_occurred(QStringLiteral("could not parse /training/networks"));
      return;
    }
    networks_ = std::move(parsed);
    rebuild_network_cards();
    emit networks_loaded(static_cast<int>(networks_.size()));
    if (plan_.output_name.empty() && networks_.empty()) {
      status_strip_->set_empty(QStringLiteral("No pinned training plan"),
                               QStringLiteral("The plan comes from pipeline/src/train/lora; run a "
                                              "training setup to populate it."));
    }
  });
  load_workbench_runs();
}

void TrainingWidget::set_data_root(const std::string& data_root) {
  const auto name = std::filesystem::path(data_root).filename().string();
  const bool sandbox = name == "sandbox" || name.rfind("sandbox", 0) == 0;
  if (synthetic_mark_) synthetic_mark_->setVisible(sandbox);
}

void TrainingWidget::build_ui() {
  auto* root = new QVBoxLayout(this);
  synthetic_mark_ = new QLabel(QStringLiteral("Synthetic"), this);
  synthetic_mark_->setObjectName("syntheticMark");
  synthetic_mark_->setVisible(false);
  root->addWidget(synthetic_mark_);
  auto* intro = new QLabel(
      QStringLiteral("Pinned LoRA plans, dataset browser, and Workbench L2 train / fine-tune launch & live monitor."),
      this);
  root->addWidget(intro);

  auto* columns = new QHBoxLayout();
  root->addLayout(columns, /*stretch*/ 1);

  auto* left_scroll = new QScrollArea(this);
  left_scroll->setWidgetResizable(true);
  auto* left = new QWidget(left_scroll);
  left->setLayout(new QVBoxLayout(left));
  networks_host_ = left;
  left_scroll->setWidget(left);
  columns->addWidget(left_scroll, /*stretch*/ 2);

  auto* right = new QWidget(this);
  auto* right_layout = new QVBoxLayout(right);
  plan_host_ = new QWidget(right);
  plan_host_->setLayout(new QVBoxLayout(plan_host_));
  right_layout->addWidget(plan_host_, /*stretch*/ 1);

  auto* dataset_group = new QFrame(right);
  dataset_group->setFrameShape(QFrame::StyledPanel);
  auto* dataset_layout = new QVBoxLayout(dataset_group);
  dataset_layout->addWidget(new QLabel(QStringLiteral("Dataset"), dataset_group));
  auto* dataset_row = new QHBoxLayout();
  dataset_edit_ = new QLineEdit(dataset_group);
  auto* browse_button = new QPushButton(QStringLiteral("Browse"), dataset_group);
  browse_button->setObjectName("trainingBrowse");
  dataset_row->addWidget(dataset_edit_, /*stretch*/ 1);
  dataset_row->addWidget(browse_button);
  dataset_layout->addLayout(dataset_row);
  browse_path_label_ = new QLabel(dataset_group);
  dataset_layout->addWidget(browse_path_label_);
  directories_list_ = new QListWidget(dataset_group);
  dataset_layout->addWidget(directories_list_, /*stretch*/ 1);
  right_layout->addWidget(dataset_group, /*stretch*/ 1);
  columns->addWidget(right, /*stretch*/ 1);

  // Workbench L2 Live Runs (train / finetune launch + log/metric/checkpoint stream).
  auto* wb_group = new QFrame(this);
  wb_group->setFrameShape(QFrame::StyledPanel);
  auto* wb_layout = new QVBoxLayout(wb_group);
  auto* wb_title = new QLabel(QStringLiteral("<b>Workbench L2 Runs</b> (train / finetune launch & live stream)"), wb_group);
  wb_layout->addWidget(wb_title);

  auto* wb_controls = new QHBoxLayout();
  wb_kind_combo_ = new QComboBox(wb_group);
  wb_kind_combo_->addItems({QStringLiteral("train"), QStringLiteral("finetune")});
  wb_name_edit_ = new QLineEdit(wb_group);
  wb_name_edit_->setPlaceholderText(QStringLiteral("run-name"));
  wb_name_edit_->setText(QStringLiteral("train-run"));
  wb_gpu_check_ = new QCheckBox(QStringLiteral("GPU"), wb_group);
  wb_gpu_check_->setChecked(false);
  wb_slot_spin_ = new QSpinBox(wb_group);
  wb_slot_spin_->setRange(0, 7);
  wb_slot_spin_->setPrefix(QStringLiteral("slot "));
  wb_dry_run_check_ = new QCheckBox(QStringLiteral("Dry-run"), wb_group);
  wb_dry_run_check_->setChecked(true);
  wb_overrides_edit_ = new QLineEdit(wb_group);
  wb_overrides_edit_->setPlaceholderText(QStringLiteral("Hydra overrides (space-separated)"));
  wb_launch_btn_ = new QPushButton(QStringLiteral("Launch"), wb_group);
  wb_launch_btn_->setObjectName("trainingLaunch");
  wb_stop_btn_ = new QPushButton(QStringLiteral("Stop"), wb_group);
  wb_stop_btn_->setObjectName("trainingStop");
  auto* wb_refresh_btn = new QPushButton(QStringLiteral("Refresh"), wb_group);
  wb_refresh_btn->setObjectName("trainingRefresh");
  wb_controls->addWidget(wb_kind_combo_);
  wb_controls->addWidget(wb_name_edit_, 1);
  wb_controls->addWidget(wb_gpu_check_);
  wb_controls->addWidget(wb_slot_spin_);
  wb_controls->addWidget(wb_dry_run_check_);
  wb_controls->addWidget(wb_overrides_edit_, 2);
  wb_controls->addWidget(wb_launch_btn_);
  wb_controls->addWidget(wb_stop_btn_);
  wb_controls->addWidget(wb_refresh_btn);
  wb_layout->addLayout(wb_controls);

  auto* wb_body = new QHBoxLayout();
  wb_runs_list_ = new QListWidget(wb_group);
  wb_runs_list_->setMaximumHeight(150);
  wb_body->addWidget(wb_runs_list_, 1);

  auto* wb_tabs = new QTabWidget(wb_group);
  wb_tabs->setMaximumHeight(160);
  wb_logs_view_ = new QPlainTextEdit(wb_tabs);
  wb_logs_view_->setReadOnly(true);
  wb_metrics_list_ = new QListWidget(wb_tabs);
  wb_ckpts_list_ = new QListWidget(wb_tabs);
  wb_tabs->addTab(wb_logs_view_, QStringLiteral("Logs"));
  wb_tabs->addTab(wb_metrics_list_, QStringLiteral("Metrics"));
  wb_tabs->addTab(wb_ckpts_list_, QStringLiteral("Checkpoints"));
  // The Bench run name is a server-side directory key, independent of the
  // Workbench launch ID. List eligible runs only when this tab is opened.
  auto* norm_page = new QWidget(wb_tabs);
  auto* norm_layout = new QVBoxLayout(norm_page);
  auto* norm_row = new QHBoxLayout();
  norm_runs_ = new QComboBox(norm_page);
  norm_runs_->setObjectName("normRuns");
  norm_runs_->setAccessibleName(tr("Training run"));
  auto* norm_refresh = new QPushButton(tr("Refresh runs"), norm_page);
  norm_load_ = new QPushButton(tr("Compute norms"), norm_page);
  norm_load_->setObjectName("computeNorms");
  norm_load_->setEnabled(false);
  norm_row->addWidget(norm_runs_, 1);
  norm_row->addWidget(norm_refresh);
  norm_row->addWidget(norm_load_);
  auto* curves = new QPushButton(tr("Curves and settings"), norm_page);
  curves->setObjectName("trainingCurves");
  norm_row->addWidget(curves);
  connect(curves, &QPushButton::clicked, this, [this] {
    const auto name = norm_runs_->currentText();
    if (name.isEmpty()) { norm_status_->setText(tr("Select a run first.")); return; }
    const auto path = QStringLiteral("/research/bench/training/") + QString::fromLatin1(QUrl::toPercentEncoding(name));
    api_.get(path, [this, name, generation = norm_generation_](const ApiResponse& reply) {
      if (name != norm_runs_->currentText() || generation != norm_generation_) return;
      auto row = reply.json.object();
      if (!reply.ok || row["name"].toString() != name) {
        norm_status_->setText(tr("Cannot read the recorded metrics for %1.").arg(name));
        return;
      }
      if (norm_tree_->property("normRun").toString() == name)
        row["epochs"] = norm_tree_->property("normEpochs").toJsonArray();
      // The Training reply has no checkpoints. The launcher lists those of its own runs, named wb-<id>.
      static const QRegularExpression launched(QStringLiteral("^wb-([a-f0-9]{12,32})$"));
      const auto id = launched.match(name).captured(1);
      if (id.isEmpty()) { records::show_record(this, records::reply_run(row)); return; }
      api_.get(QStringLiteral("/workbench/runs/%1/checkpoints").arg(id),
               [this, name, generation, row](const ApiResponse& list) mutable {
                 if (name != norm_runs_->currentText() || generation != norm_generation_) return;
                 const QJsonValue rows = list.json.object().value(QStringLiteral("checkpoints"));
                 if (list.ok && rows.isArray()) row["checkpoints"] = rows;
                 auto run = records::reply_run(row);
                 if (!run.data.value(QStringLiteral("checkpoints")).isArray()) run.notes << tr("The run's checkpoint list could not be read.");
                 records::show_record(this, run);
               });
    });
  });
  norm_layout->addLayout(norm_row);
  norm_status_ = new QLabel(norm_page);
  norm_status_->setTextFormat(Qt::PlainText);
  norm_status_->setWordWrap(true);
  norm_layout->addWidget(norm_status_);
  norm_tree_ = new QTreeWidget(norm_page);
  norm_tree_->setObjectName("epochNorms");
  norm_tree_->setHeaderLabels({tr("Checkpoint / layer"), tr("Norm"), tr("Stable rank")});
  norm_tree_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
  norm_tree_->header()->setStretchLastSection(false);
  norm_tree_->setMinimumHeight(120);
  norm_layout->addWidget(norm_tree_, 1);
  wb_tabs->addTab(norm_page, tr("Layer norms"));
  connect(wb_tabs, &QTabWidget::currentChanged, this, [this, wb_tabs, norm_page] {
    const bool show_norms = wb_tabs->currentWidget() == norm_page;
    wb_tabs->setMaximumHeight(show_norms ? 340 : 160);
    if (show_norms) load_norm_runs();
  });
  connect(norm_refresh, &QPushButton::clicked, this, &TrainingWidget::load_norm_runs);
  connect(norm_load_, &QPushButton::clicked, this, &TrainingWidget::load_norms);
  connect(norm_runs_, &QComboBox::currentIndexChanged, this, [this] {
    ++norm_generation_;
    norm_tree_->clear();
    norm_status_->clear();
    norm_load_->setEnabled(!norm_runs_->currentText().isEmpty());
  });
  wb_body->addWidget(wb_tabs, 2);
  wb_layout->addLayout(wb_body);
  root->addWidget(wb_group);

  auto* compare_group = new QFrame(this);
  compare_group->setObjectName("checkpointCompare");
  compare_group->setFrameShape(QFrame::StyledPanel);
  auto* compare_layout = new QVBoxLayout(compare_group);
  compare_layout->addWidget(new QLabel(
      QStringLiteral("Compare saved checkpoint samples. Nothing here renders a new image."),
      compare_group));
  compare_tabs_ = new QTabWidget(compare_group);
  compare_tabs_->setObjectName("compareTabs");

  auto* grid_page = new QWidget(compare_tabs_);
  auto* grid_layout = new QVBoxLayout(grid_page);
  sample_grid_status_ = new QLabel(grid_page);
  sample_grid_status_->setObjectName("sampleGridStatus");
  sample_grid_status_->setWordWrap(true);
  sample_grid_table_ = new QTableWidget(grid_page);
  sample_grid_table_->setObjectName("sampleGrid");
  sample_grid_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  sample_grid_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  grid_layout->addWidget(sample_grid_status_);
  grid_layout->addWidget(sample_grid_table_, 1);
  compare_tabs_->addTab(grid_page, QStringLiteral("Sample grid"));

  auto* slider_page = new QWidget(compare_tabs_);
  auto* slider_layout = new QVBoxLayout(slider_page);
  auto* slider_row = new QHBoxLayout();
  compare_base_combo_ = new QComboBox(slider_page);
  compare_base_combo_->setObjectName("compareBase");
  step_slider_ = new QSlider(Qt::Horizontal, slider_page);
  step_slider_->setObjectName("stepSlider");
  step_slider_->setEnabled(false);
  slider_row->addWidget(new QLabel(QStringLiteral("Base run"), slider_page));
  slider_row->addWidget(compare_base_combo_);
  slider_row->addWidget(step_slider_, 1);
  slider_layout->addLayout(slider_row);
  slider_status_ = new QLabel(slider_page);
  slider_status_->setObjectName("sliderStatus");
  slider_status_->setWordWrap(true);
  slider_diff_ = new QLabel(slider_page);
  slider_diff_->setObjectName("sliderDiff");
  slider_diff_->setWordWrap(true);
  slider_table_ = new QTableWidget(slider_page);
  slider_table_->setObjectName("sliderSamples");
  slider_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  slider_layout->addWidget(slider_status_);
  slider_layout->addWidget(slider_diff_);
  slider_layout->addWidget(slider_table_, 1);
  compare_tabs_->addTab(slider_page, QStringLiteral("Step slider"));

  auto* sweep_page = new QWidget(compare_tabs_);
  auto* sweep_layout = new QVBoxLayout(sweep_page);
  sweep_status_ = new QLabel(sweep_page);
  sweep_status_->setObjectName("sweepStatus");
  sweep_status_->setWordWrap(true);
  sweep_table_ = new QTableWidget(sweep_page);
  sweep_table_->setObjectName("sweepGrid");
  sweep_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  sweep_layout->addWidget(sweep_status_);
  sweep_layout->addWidget(sweep_table_, 1);
  compare_tabs_->addTab(sweep_page, QStringLiteral("Sweep grid"));

  compare_layout->addWidget(compare_tabs_, 1);
  root->addWidget(compare_group);
  connect(step_slider_, &QSlider::valueChanged, this, [this](int) { rebuild_slider_view(); });
  connect(compare_base_combo_, &QComboBox::currentIndexChanged, this, [this](int index) {
    if (index < 0 || index >= static_cast<int>(compare_.runs.size())) return;
    compare_base_id_ = compare_.runs[static_cast<size_t>(index)].id;
    rebuild_slider_view();
  });
  rebuild_compare_views();

  wb_poll_timer_ = new QTimer(this);
  wb_poll_timer_->setInterval(1500);
  connect(wb_poll_timer_, &QTimer::timeout, this, [this] { poll_selected_workbench_run(false); });
  connect(wb_launch_btn_, &QPushButton::clicked, this, [this] { launch_workbench_run(); });
  connect(wb_stop_btn_, &QPushButton::clicked, this, [this] { stop_selected_workbench_run(); });
  connect(wb_refresh_btn, &QPushButton::clicked, this, [this] { load_workbench_runs(); });
  connect(wb_runs_list_, &QListWidget::currentRowChanged, this, [this](int row) {
    if (row < 0 || row >= static_cast<int>(wb_runs_.size())) return;
    selected_wb_run_id_ = wb_runs_[static_cast<size_t>(row)].id;
    poll_selected_workbench_run(true);
  });

  status_label_ = new QLabel(this);
  root->addWidget(status_label_);
  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  root->insertWidget(0, status_strip_);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this] { reload(); });

  connect(browse_button, &QPushButton::clicked, this, [this] {
    const QString path = dataset_edit_->text().isEmpty() ? browse_path_label_->text()
                                                         : dataset_edit_->text();
    load_browse(path);
  });
  connect(directories_list_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
    const QString next =
        QString::fromStdString(join_browse_path(browse_path_label_->text().toStdString(),
                                                item->text().toStdString()));
    dataset_edit_->setText(next);
    load_browse(next);
  });
  connect(this, &TrainingWidget::error_occurred, this,
          [this](const QString& msg) { status_label_->setText(msg); });
}

void TrainingWidget::rebuild_network_cards() {
  QLayout* layout = networks_host_->layout();
  while (QLayoutItem* item = layout->takeAt(0)) {
    delete item->widget();
    delete item;
  }
  auto* title = new QLabel(QStringLiteral("Network plans"), networks_host_);
  title->setStyleSheet(QStringLiteral("font-weight: bold;"));
  layout->addWidget(title);
  for (const NetworkVariant& variant : networks_) {
    auto* card = new QFrame(networks_host_);
    card->setFrameShape(QFrame::StyledPanel);
    auto* card_layout = new QVBoxLayout(card);
    auto* header = new QLabel(
        QStringLiteral("<b>%1</b> — %2")
            .arg(QString::fromStdString(variant.id),
                 variant.available ? QStringLiteral("available")
                                   : QStringLiteral("unavailable")),
        card);
    card_layout->addWidget(header);
    card_layout->addWidget(new QLabel(QStringLiteral("%1 · dim %2 / alpha %3")
                                          .arg(QString::fromStdString(variant.module),
                                               QString::number(variant.dim), QString::number(variant.alpha)),
                                      card));
    if (!variant.available)
      card_layout->addWidget(new QLabel(QString::fromStdString(variant.reason), card));
    auto* command = new QPlainTextEdit(QString::fromStdString(variant.command), card);
    command->setReadOnly(true);
    command->setMaximumHeight(56);
    card_layout->addWidget(command);
    auto* copy = new QPushButton(QStringLiteral("Copy command"), card);
    card_layout->addWidget(copy);
    connect(copy, &QPushButton::clicked, this, [this, variant] {
      QApplication::clipboard()->setText(QString::fromStdString(variant.command));
      status_label_->setText(QStringLiteral("Copied %1 command.").arg(QString::fromStdString(variant.id)));
    });
    card_layout->addWidget(new QLabel(QString::fromStdString(variant.note), card));
    layout->addWidget(card);
  }
  qobject_cast<QBoxLayout*>(layout)->addStretch(1);
}

void TrainingWidget::rebuild_plan_card() {
  QLayout* layout = plan_host_->layout();
  while (QLayoutItem* item = layout->takeAt(0)) {
    delete item->widget();
    delete item;
  }
  auto* title = new QLabel(QStringLiteral("Plan"), plan_host_);
  title->setStyleSheet(QStringLiteral("font-weight: bold;"));
  layout->addWidget(title);
  layout->addWidget(new QLabel(
      QStringLiteral("<b>%1</b> · %2px · %3 epochs · %4 repeats")
          .arg(QString::fromStdString(plan_.output_name), QString::number(plan_.resolution),
               QString::number(plan_.epochs), QString::number(plan_.repeats)),
      plan_host_));
  auto* badges = new QLabel(
      QStringLiteral("checkpoint: %1 · trainer: %2 · dataset: %3 · sd-scripts %4")
          .arg(plan_.checkpoint_present ? QStringLiteral("on disk") : QStringLiteral("missing"),
               plan_.trainer_present ? QStringLiteral("present") : QStringLiteral("missing"),
               plan_.dataset_present ? QStringLiteral("present") : QStringLiteral("missing"),
               QString::fromStdString(plan_.sd_scripts_commit.substr(0, 12))),
      plan_host_);
  layout->addWidget(badges);
  auto* command = new QPlainTextEdit(QString::fromStdString(plan_.command), plan_host_);
  command->setReadOnly(true);
  command->setMaximumHeight(56);
  layout->addWidget(command);
  auto* copy = new QPushButton(QStringLiteral("Copy plan command"), plan_host_);
  layout->addWidget(copy);
  connect(copy, &QPushButton::clicked, this, [this] {
    QApplication::clipboard()->setText(QString::fromStdString(plan_.command));
    status_label_->setText(QStringLiteral("Copied pinned plan command."));
  });
  for (const std::string& note : plan_.notes) {
    auto* row = new QLabel(QStringLiteral("• ") + QString::fromStdString(note), plan_host_);
    row->setWordWrap(true);
    layout->addWidget(row);
  }
  layout->addWidget(new QLabel(QStringLiteral("This screen does not start training."), plan_host_));
  qobject_cast<QBoxLayout*>(layout)->addStretch(1);
}

void TrainingWidget::rebuild_browse_list() {
  directories_list_->clear();
  for (const std::string& directory : browse_.directories)
    directories_list_->addItem(QString::fromStdString(directory));
  browse_path_label_->setText(QString::fromStdString(browse_.path));
}

void TrainingWidget::load_browse(const QString& path) {
  get_json(QString::fromStdString(browse_url(path.toStdString())), [this](const QByteArray& body) {
    BrowseResult parsed;
    if (!parse_browse_json(QString::fromUtf8(body).toStdString(), parsed)) {
      emit error_occurred(QStringLiteral("could not parse /browse"));
      return;
    }
    browse_ = std::move(parsed);
    rebuild_browse_list();
    emit browse_loaded(static_cast<int>(browse_.directories.size()));
  });
}

void TrainingWidget::get_json(const QString& path, std::function<void(const QByteArray&)> on_ok,
                              bool optional) {
  api_.get(path, [this, path, optional, on_ok = std::move(on_ok)](
                     const rp::dashboard::ApiResponse& reply) {
    const QByteArray& body = reply.raw_body;
    const int status = reply.status;
    if (status >= 200 && status < 300) {
      on_ok(body);
    } else if (!optional) {
      in_flight_ = 0;
      const QString msg = status > 0
          ? QStringLiteral("GET %1 failed (HTTP %2)").arg(path, QString::number(status))
          : QStringLiteral("Cannot reach the control server (%1)").arg(reply.transport_error);
      // Connection-level failures and 5xx paint the strip; plain 4xx on an
      // optional resource stays a local notice only (#252).
      if (status == 0 || status >= 500) status_strip_->set_error(msg);
      emit error_occurred(msg);
    }
  });
}

void TrainingWidget::post_json(const QString& path, const std::string& json_body,
                               std::function<void(const QByteArray&)> on_ok) {
  api_.post(
      path, QByteArray::fromStdString(json_body),
      [this, path, on_ok = std::move(on_ok)](const rp::dashboard::ApiResponse& reply) {
    const QByteArray& body = reply.raw_body;
    const int status = reply.status;
    if (status >= 200 && status < 300) {
      on_ok(body);
    } else {
      const QString msg = status > 0
          ? QStringLiteral("POST %1 failed (HTTP %2)").arg(path, QString::number(status))
          : QStringLiteral("Cannot reach the control server (%1)").arg(reply.transport_error);
      status_label_->setText(msg);
      emit error_occurred(msg);
    }
  }, "application/json; charset=utf-8");
}

void TrainingWidget::rebuild_wb_runs_list() {
  wb_runs_list_->blockSignals(true);
  wb_runs_list_->clear();
  int select_row = -1;
  for (size_t i = 0; i < wb_runs_.size(); ++i) {
    const auto& r = wb_runs_[i];
    const QString gpu_tag = r.gpu
        ? QStringLiteral(" [GPU:%1]").arg(r.gpu_slot)
        : QStringLiteral(" [CPU]");
    wb_runs_list_->addItem(
        QStringLiteral("[%1] %2 · %3%4 (ckpts: %5)")
            .arg(QString::fromStdString(r.status),
                 QString::fromStdString(r.kind),
                 QString::fromStdString(r.name),
                 gpu_tag, QString::number(r.checkpoint_count)));
    if (r.id == selected_wb_run_id_) select_row = static_cast<int>(i);
  }
  if (select_row >= 0) {
    wb_runs_list_->setCurrentRow(select_row);
  } else if (!wb_runs_.empty() && selected_wb_run_id_.empty()) {
    selected_wb_run_id_ = wb_runs_[0].id;
    wb_runs_list_->setCurrentRow(0);
  }
  wb_runs_list_->blockSignals(false);
}

void TrainingWidget::load_norm_runs() {
  const auto previous = norm_runs_->currentText();
  // Keep the last good run list and norms until a successful reply replaces them.
  norm_load_->setEnabled(false);
  norm_status_->setText(tr("Loading training runs…"));
  api_.get("/research/bench/training", [this, previous, generation = ++norm_generation_](const ApiResponse& res) {
    if (generation != norm_generation_) return;
    if (!res.ok || !res.json.object()["runs"].isArray()) {
      norm_load_->setEnabled(norm_runs_->count() > 0);
      norm_status_->setText(res.status == 403 || res.status == 401
          ? tr("Training diagnostics require overseer access.") : tr("Training runs unavailable."));
      return;
    }
    const QSignalBlocker blocker(norm_runs_);
    norm_runs_->clear();
    norm_tree_->clear();
    for (const auto& value : res.json.object()["runs"].toArray()) {
      const auto name = value.toObject()["name"].toString();
      if (!name.isEmpty()) norm_runs_->addItem(name);
    }
    const int selected = norm_runs_->findText(previous);
    if (selected >= 0) norm_runs_->setCurrentIndex(selected);
    norm_load_->setEnabled(norm_runs_->count() > 0);
    norm_status_->setText(norm_runs_->count() ? tr("Compute layer norms for the selected run.")
                                              : tr("No training runs available."));
  });
}

void TrainingWidget::load_norms() {
  const auto name = norm_runs_->currentText();
  if (name.isEmpty()) return;
  norm_tree_->clear();
  norm_load_->setEnabled(false);
  norm_status_->setText(tr("Computing layer norms…"));
  const auto path = QStringLiteral("/research/bench/training/") +
                    QString::fromLatin1(QUrl::toPercentEncoding(name)) + "/norms";
  api_.get(path, [this, name, generation = ++norm_generation_](const ApiResponse& res) {
    if (generation != norm_generation_ || name != norm_runs_->currentText()) return;
    norm_load_->setEnabled(true);
    const auto report = res.json.object();
    if (!res.ok || report["name"].toString() != name || !report["epochs"].isArray()) {
      norm_status_->setText(tr("Layer norms unavailable for %1 (HTTP %2).").arg(name).arg(res.status));
      return;
    }
    norm_tree_->setProperty("normRun", name);
    norm_tree_->setProperty("normEpochs", report["epochs"].toArray());
    render_norms(report);
  });
}

void TrainingWidget::render_norms(const QJsonObject& report) {
  const auto epochs = report["epochs"].toArray();
  norm_status_->setText(epochs.isEmpty() ? tr("No saved checkpoints for this run.") : report["warning"].toString());
  auto number = [](const QJsonValue& value) {
    return value.isDouble() ? QString::number(value.toDouble(), 'g', 8) : QStringLiteral("—");
  };
  for (const auto& value : epochs) {
    const auto epoch = value.toObject();
    const auto label = epoch["final"].toBool() ? tr("Final") : tr("Epoch %1").arg(epoch["epoch"].toInt());
    auto* entry = new QTreeWidgetItem(norm_tree_, {label + " · " + epoch["file"].toString()});
    const auto layers = epoch["layers"].toArray();
    if (layers.isEmpty()) new QTreeWidgetItem(entry, {epoch["error"].toString(tr("No measured layers"))});
    for (const auto& data : layers) {
      const auto layer = data.toObject();
      new QTreeWidgetItem(entry, {layer["name"].toString(), number(layer["norm"]), number(layer["stable_rank"])});
    }
    if (norm_tree_->topLevelItemCount() == 1) entry->setExpanded(true);
  }
}

void TrainingWidget::load_workbench_runs() {
  get_json(QStringLiteral("/workbench/runs?kind=train,finetune"),
           [this](const QByteArray& body) {
             std::vector<WorkbenchRunSummary> parsed;
             if (!parse_workbench_runs_json(QString::fromUtf8(body).toStdString(), parsed)) return;
             wb_runs_ = std::move(parsed);
             rebuild_wb_runs_list();
             emit workbench_runs_loaded(static_cast<int>(wb_runs_.size()));
             if (!selected_wb_run_id_.empty()) {
               poll_selected_workbench_run(true);
             }
           },
           /*optional=*/true);
}

void TrainingWidget::poll_selected_workbench_run(bool reset_cursors) {
  if (selected_wb_run_id_.empty()) return;
  if (reset_cursors) {
    wb_log_seq_ = 0;
    wb_metric_seq_ = 0;
    wb_ckpt_seq_ = 0;
    wb_logs_view_->clear();
    wb_metrics_list_->clear();
    wb_ckpts_list_->clear();
  }
  const QString path =
      QStringLiteral("/workbench/runs/%1?since_log=%2&since_metric=%3&since_checkpoint=%4")
          .arg(QString::fromStdString(selected_wb_run_id_), QString::number(wb_log_seq_),
               QString::number(wb_metric_seq_), QString::number(wb_ckpt_seq_));
  get_json(path,
           [this](const QByteArray& body) {
             WorkbenchRunDetail detail;
             if (!parse_workbench_run_detail_json(QString::fromUtf8(body).toStdString(), detail)) {
               return;
             }
             wb_log_seq_ = detail.next_log_seq;
             wb_metric_seq_ = detail.next_metric_seq;
             wb_ckpt_seq_ = detail.next_checkpoint_seq;
             for (const auto& l : detail.logs) {
               wb_logs_view_->appendPlainText(QString::fromStdString(l.line));
             }
             for (const auto& m : detail.metrics) {
               const QString prefix = m.step >= 0
                   ? QStringLiteral("step %1: ").arg(m.step)
                   : QString();
               wb_metrics_list_->addItem(prefix + QString::fromStdString(m.summary));
             }
             for (const auto& c : detail.checkpoints) {
               const QString prefix = c.step >= 0
                   ? QStringLiteral("step %1 · ").arg(c.step)
                   : QString();
               wb_ckpts_list_->addItem(prefix + QString::fromStdString(c.path));
             }
             if (is_terminal_run_status(detail.summary.status)) {
               wb_poll_timer_->stop();
             } else if (!wb_poll_timer_->isActive()) {
               wb_poll_timer_->start();
             }
           },
           /*optional=*/true);
}

void TrainingWidget::launch_workbench_run() {
  const std::string kind = wb_kind_combo_->currentText().toStdString();
  const std::string name = wb_name_edit_->text().trimmed().isEmpty()
      ? (kind + "-run")
      : wb_name_edit_->text().trimmed().toStdString();
  std::vector<std::string> overrides;
  for (const QString& tok :
       wb_overrides_edit_->text().split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
    overrides.push_back(tok.toStdString());
  }
  const std::string payload = build_workbench_launch_payload(
      kind, name, wb_gpu_check_->isChecked(), wb_slot_spin_->value(),
      wb_dry_run_check_->isChecked(), overrides);
  post_json(QStringLiteral("/workbench/runs"), payload, [this](const QByteArray& body) {
    WorkbenchRunDetail detail;
    if (parse_workbench_run_detail_json(QString::fromUtf8(body).toStdString(), detail)) {
      selected_wb_run_id_ = detail.summary.id;
      status_label_->setText(
          QStringLiteral("Launched workbench run %1 (%2).")
              .arg(QString::fromStdString(detail.summary.name),
                   QString::fromStdString(detail.summary.id)));
      load_workbench_runs();
    }
  });
}

bool TrainingWidget::load_compare_json(const std::string& body) {
  CompareFixture parsed;
  if (!parse_compare_fixture_json(body, parsed) || parsed.runs.size() < 2) return false;
  compare_ = std::move(parsed);
  compare_base_id_ = compare_.runs.front().id;
  rebuild_compare_views();
  return true;
}

int TrainingWidget::compare_step() const {
  if (compare_steps_.empty() || step_slider_ == nullptr) return -1;
  const int index = step_slider_->value();
  if (index < 0 || index >= static_cast<int>(compare_steps_.size())) return -1;
  return compare_steps_[static_cast<size_t>(index)];
}

QString TrainingWidget::compare_slider_status() const {
  return slider_status_ ? slider_status_->text() : QString();
}

void TrainingWidget::set_compare_step_index(int index) {
  if (step_slider_ == nullptr || compare_steps_.empty()) return;
  if (index < 0) index = 0;
  if (index >= static_cast<int>(compare_steps_.size())) {
    index = static_cast<int>(compare_steps_.size()) - 1;
  }
  step_slider_->setValue(index);
}

void TrainingWidget::set_compare_base_run(const std::string& id) {
  compare_base_id_ = id;
  if (compare_base_combo_ == nullptr) return;
  for (int i = 0; i < compare_base_combo_->count(); ++i) {
    if (compare_base_combo_->itemData(i).toString().toStdString() == id) {
      compare_base_combo_->setCurrentIndex(i);
      break;
    }
  }
  rebuild_slider_view();
}

void TrainingWidget::rebuild_compare_views() {
  compare_grid_ = SampleGrid{};
  sweep_grid_ = SweepGrid{};
  compare_steps_.clear();
  if (compare_.runs.size() >= 2) {
    compare_grid_ = build_sample_grid(compare_.runs[0], compare_.runs[1]);
    compare_steps_ = union_sample_steps(compare_.runs[0], compare_.runs[1]);
  }
  if (compare_.has_sweep) sweep_grid_ = compare_.sweep;
  if (compare_base_combo_ != nullptr) {
    const QSignalBlocker blocker(compare_base_combo_);
    compare_base_combo_->clear();
    for (const SampleRun& run : compare_.runs) {
      compare_base_combo_->addItem(QString::fromStdString(run.name.empty() ? run.id : run.name),
                                   QString::fromStdString(run.id));
    }
    if (!compare_base_id_.empty()) {
      for (int i = 0; i < compare_base_combo_->count(); ++i) {
        if (compare_base_combo_->itemData(i).toString().toStdString() == compare_base_id_) {
          compare_base_combo_->setCurrentIndex(i);
          break;
        }
      }
    }
  }
  if (step_slider_ != nullptr) {
    const QSignalBlocker blocker(step_slider_);
    if (compare_steps_.empty()) {
      step_slider_->setEnabled(false);
      step_slider_->setRange(0, 0);
    } else {
      step_slider_->setEnabled(true);
      step_slider_->setRange(0, static_cast<int>(compare_steps_.size()) - 1);
      if (step_slider_->value() > step_slider_->maximum()) step_slider_->setValue(0);
    }
  }
  rebuild_sample_grid();
  rebuild_slider_view();
  rebuild_sweep_grid();
}

void TrainingWidget::rebuild_sample_grid() {
  if (sample_grid_table_ == nullptr || sample_grid_status_ == nullptr) return;
  sample_grid_table_->clear();
  if (compare_.runs.size() < 2) {
    sample_grid_status_->setText(QStringLiteral("Load two runs with saved samples to compare."));
    sample_grid_table_->setRowCount(0);
    sample_grid_table_->setColumnCount(0);
    return;
  }
  const QString left_name = QString::fromStdString(
      compare_.runs[0].name.empty() ? compare_.runs[0].id : compare_.runs[0].name);
  const QString right_name = QString::fromStdString(
      compare_.runs[1].name.empty() ? compare_.runs[1].id : compare_.runs[1].name);
  sample_grid_table_->setColumnCount(6);
  sample_grid_table_->setHorizontalHeaderLabels(
      {QStringLiteral("Epoch"), QStringLiteral("Prompt / seed"), QStringLiteral("Strength"),
       left_name, right_name, QStringLiteral("Pair")});
  sample_grid_table_->setRowCount(static_cast<int>(compare_grid_.pairs.size()));
  for (int row = 0; row < static_cast<int>(compare_grid_.pairs.size()); ++row) {
    const SamplePair& pair = compare_grid_.pairs[static_cast<size_t>(row)];
    sample_grid_table_->setItem(row, 0, new QTableWidgetItem(QString::number(pair.key.epoch)));
    QString prompt = QString::fromStdString(pair.key.prompt);
    if (!pair.key.prompt_revision.empty()) {
      prompt += QStringLiteral(" @") + QString::fromStdString(pair.key.prompt_revision);
    }
    prompt += QStringLiteral(" · seed ") + QString::fromStdString(pair.key.seed);
    sample_grid_table_->setItem(row, 1, new QTableWidgetItem(prompt));
    sample_grid_table_->setItem(row, 2, new QTableWidgetItem(QString::fromStdString(pair.key.strength)));
    sample_grid_table_->setItem(
        row, 3, new QTableWidgetItem(pair.left.present ? QString::fromStdString(pair.left.sample.path)
                                                       : QStringLiteral("empty")));
    sample_grid_table_->setItem(
        row, 4, new QTableWidgetItem(pair.right.present ? QString::fromStdString(pair.right.sample.path)
                                                        : QStringLiteral("empty")));
    sample_grid_table_->setItem(
        row, 5, new QTableWidgetItem(pair.left.present && pair.right.present ? QStringLiteral("matched")
                                                                            : QStringLiteral("unmatched")));
  }
  QString epochs;
  for (size_t i = 0; i < compare_grid_.epochs.size(); ++i) {
    if (i) epochs += QStringLiteral(", ");
    epochs += QString::number(compare_grid_.epochs[i]);
  }
  sample_grid_status_->setText(
      QStringLiteral("Epochs %1 · %2 matched pairs · %3 unmatched. Missing cells stay empty.")
          .arg(epochs, QString::number(compare_grid_.matched), QString::number(compare_grid_.unmatched)));
}

void TrainingWidget::rebuild_slider_view() {
  if (slider_status_ == nullptr || slider_diff_ == nullptr || slider_table_ == nullptr) return;
  slider_table_->clear();
  if (compare_.runs.size() < 2 || compare_steps_.empty()) {
    slider_status_->setText(QStringLiteral("No saved sample steps to slide through."));
    slider_diff_->clear();
    slider_table_->setRowCount(0);
    slider_table_->setColumnCount(0);
    return;
  }
  const int step = compare_step();
  const SliderView view =
      slider_at_step(compare_.runs[0], compare_.runs[1], step, compare_base_id_);
  slider_status_->setText(QStringLiteral("Step %1 · %2 · %3")
                              .arg(QString::number(step), QString::fromStdString(view.left.status),
                                   QString::fromStdString(view.right.status)));
  slider_diff_->setText(QString::fromStdString(view.diff_from_base));

  slider_table_->setColumnCount(3);
  slider_table_->setHorizontalHeaderLabels(
      {QStringLiteral("Cell"),
       QString::fromStdString(compare_.runs[0].name.empty() ? compare_.runs[0].id : compare_.runs[0].name),
       QString::fromStdString(compare_.runs[1].name.empty() ? compare_.runs[1].id : compare_.runs[1].name)});
  std::vector<SampleKey> keys;
  auto collect = [&](const SampleRun& run) {
    for (const SavedSample& sample : run.samples) {
      if (sample.step != step) continue;
      const SampleKey key = sample_key(sample);
      bool seen = false;
      for (const SampleKey& existing : keys) {
        if (same_sample_key(existing, key)) {
          seen = true;
          break;
        }
      }
      if (!seen) keys.push_back(key);
    }
  };
  collect(compare_.runs[0]);
  collect(compare_.runs[1]);
  slider_table_->setRowCount(static_cast<int>(keys.size()));
  auto path_at = [&](const SampleRun& run, const SampleKey& key) {
    for (const SavedSample& sample : run.samples) {
      if (sample.step == step && same_sample_key(sample_key(sample), key)) {
        return QString::fromStdString(sample.path);
      }
    }
    return QStringLiteral("empty");
  };
  for (int row = 0; row < static_cast<int>(keys.size()); ++row) {
    const SampleKey& key = keys[static_cast<size_t>(row)];
    slider_table_->setItem(row, 0, new QTableWidgetItem(QString::fromStdString(sample_key_label(key))));
    slider_table_->setItem(row, 1, new QTableWidgetItem(path_at(compare_.runs[0], key)));
    slider_table_->setItem(row, 2, new QTableWidgetItem(path_at(compare_.runs[1], key)));
  }
}

void TrainingWidget::rebuild_sweep_grid() {
  if (sweep_table_ == nullptr || sweep_status_ == nullptr) return;
  sweep_table_->clear();
  if (!compare_.has_sweep || sweep_grid_.columns.empty()) {
    sweep_status_->setText(QStringLiteral("No saved sweep samples."));
    sweep_table_->setRowCount(0);
    sweep_table_->setColumnCount(0);
    return;
  }
  sweep_table_->setColumnCount(1 + static_cast<int>(sweep_grid_.columns.size()));
  QStringList headers{QStringLiteral("Epoch / prompt / seed / strength")};
  for (const SweepColumn& column : sweep_grid_.columns) {
    headers << QString::fromStdString(sweep_grid_.changed + " " + column.value);
  }
  sweep_table_->setHorizontalHeaderLabels(headers);
  sweep_table_->setRowCount(static_cast<int>(sweep_grid_.rows.size()));
  int missing = 0;
  for (int row = 0; row < static_cast<int>(sweep_grid_.rows.size()); ++row) {
    sweep_table_->setItem(
        row, 0, new QTableWidgetItem(QString::fromStdString(sample_key_label(sweep_grid_.rows[static_cast<size_t>(row)]))));
    for (int col = 0; col < static_cast<int>(sweep_grid_.columns.size()); ++col) {
      const SampleCell& cell = sweep_grid_.cells[static_cast<size_t>(row)][static_cast<size_t>(col)];
      if (!cell.present) ++missing;
      sweep_table_->setItem(row, col + 1,
                            new QTableWidgetItem(cell.present ? QString::fromStdString(cell.sample.path)
                                                              : QStringLiteral("empty")));
    }
  }
  sweep_status_->setText(QStringLiteral("Sweep by %1 · %2 rows · %3 empty cells.")
                             .arg(QString::fromStdString(sweep_grid_.changed),
                                  QString::number(sweep_grid_.rows.size()), QString::number(missing)));
}

void TrainingWidget::stop_selected_workbench_run() {
  if (selected_wb_run_id_.empty()) return;
  const QString path =
      QStringLiteral("/workbench/runs/%1/stop").arg(QString::fromStdString(selected_wb_run_id_));
  post_json(path, "{}", [this](const QByteArray&) {
    status_label_->setText(QStringLiteral("Requested stop for run %1.")
                               .arg(QString::fromStdString(selected_wb_run_id_)));
    load_workbench_runs();
  });
}

TrainingScreen::TrainingScreen(QWidget* parent) : widget_(new TrainingWidget(parent)) {}

rp::dashboard::ScreenDescriptor TrainingScreen::descriptor() const {
  return {"training", "Training", "Creation & Pipeline",
          "Pinned LoRA training plan and network variants; the dashboard never starts a run."};
}

void TrainingScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  widget_->set_api_client(ctx.api);
  widget_->set_data_root(ctx.data_root);
}

void TrainingScreen::on_activated(const rp::dashboard::NavigationRequest& request) {
  (void)request;
  widget_->reload();
}

}  // namespace rp::dashboard::training
