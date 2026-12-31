#pragma once

// Qt 6 Widgets Training screen (#229): pinned LoRA plan (GET /training),
// network plans (GET /training/networks), dataset browser (GET /browse).
// The dashboard does not launch training. Ports dashboard/src/screens/Training.tsx.

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QTreeWidget>
#include <QWidget>

#include <string>
#include <vector>

#include "training_model.hpp"
#include "ui/frame/screen_status_strip.hpp"
#include "net/api_link.hpp"

#include "core/screen.h"

namespace rp::dashboard::training {

class TrainingWidget : public QWidget {
  Q_OBJECT

 public:
  explicit TrainingWidget(QWidget* parent = nullptr);

  void set_api_client(rp::dashboard::ApiClient* api) { api_.use(api); }
  void set_data_root(const std::string& data_root);
  void reload();

  const TrainingPlan& plan() const { return plan_; }
  const std::vector<NetworkVariant>& networks() const { return networks_; }
  const BrowseResult& browse() const { return browse_; }
  const std::vector<WorkbenchRunSummary>& workbench_runs() const { return wb_runs_; }
  QString dataset_dir() const;

  bool load_compare_json(const std::string& body);
  const SampleGrid& compare_grid() const { return compare_grid_; }
  const SweepGrid& sweep_grid() const { return sweep_grid_; }
  const std::vector<int>& compare_steps() const { return compare_steps_; }
  int compare_step() const;
  QString compare_slider_status() const;
  void set_compare_step_index(int index);
  void set_compare_base_run(const std::string& id);

 signals:
  void plan_loaded();
  void networks_loaded(int count);
  void browse_loaded(int directories);
  void workbench_runs_loaded(int count);
  void error_occurred(const QString& message);

 private:
  void build_ui();
  void rebuild_network_cards();
  void rebuild_plan_card();
  void rebuild_browse_list();
  void rebuild_wb_runs_list();
  void load_browse(const QString& path);
  void load_workbench_runs();
  void load_norm_runs();
  void load_norms();
  void render_norms(const QJsonObject& report);
  void poll_selected_workbench_run(bool reset_cursors);
  void launch_workbench_run();
  void stop_selected_workbench_run();
  void rebuild_compare_views();
  void rebuild_sample_grid();
  void rebuild_slider_view();
  void rebuild_sweep_grid();
  void get_json(const QString& path, std::function<void(const QByteArray&)> on_ok,
                bool optional = false);
  void post_json(const QString& path, const std::string& json_body,
                 std::function<void(const QByteArray&)> on_ok);

  rp::dashboard::ApiLink api_{this};
  rp::dashboard::common::ScreenStatusStrip* status_strip_ = nullptr;
  int in_flight_ = 0;
  TrainingPlan plan_;
  std::vector<NetworkVariant> networks_;
  BrowseResult browse_;
  std::vector<WorkbenchRunSummary> wb_runs_;
  std::string selected_wb_run_id_;
  int wb_log_seq_ = 0;
  int wb_metric_seq_ = 0;
  int wb_ckpt_seq_ = 0;

  QWidget* networks_host_ = nullptr;
  QWidget* plan_host_ = nullptr;
  QLineEdit* dataset_edit_ = nullptr;
  QLabel* browse_path_label_ = nullptr;
  QListWidget* directories_list_ = nullptr;
  QLabel* status_label_ = nullptr;

  // L2 Workbench Launch & Monitor panel.
  QComboBox* wb_kind_combo_ = nullptr;
  QLineEdit* wb_name_edit_ = nullptr;
  QCheckBox* wb_gpu_check_ = nullptr;
  QSpinBox* wb_slot_spin_ = nullptr;
  QCheckBox* wb_dry_run_check_ = nullptr;
  QLineEdit* wb_overrides_edit_ = nullptr;
  QPushButton* wb_launch_btn_ = nullptr;
  QPushButton* wb_stop_btn_ = nullptr;
  QLabel* synthetic_mark_ = nullptr;
  QListWidget* wb_runs_list_ = nullptr;
  QPlainTextEdit* wb_logs_view_ = nullptr;
  QListWidget* wb_metrics_list_ = nullptr;
  QListWidget* wb_ckpts_list_ = nullptr;
  QComboBox* norm_runs_ = nullptr;
  QPushButton* norm_load_ = nullptr;
  QLabel* norm_status_ = nullptr;
  QTreeWidget* norm_tree_ = nullptr;
  int norm_generation_ = 0;
  QTimer* wb_poll_timer_ = nullptr;

  CompareFixture compare_;
  SampleGrid compare_grid_;
  SweepGrid sweep_grid_;
  std::vector<int> compare_steps_;
  std::string compare_base_id_;
  QTabWidget* compare_tabs_ = nullptr;
  QTableWidget* sample_grid_table_ = nullptr;
  QLabel* sample_grid_status_ = nullptr;
  QComboBox* compare_base_combo_ = nullptr;
  QSlider* step_slider_ = nullptr;
  QLabel* slider_status_ = nullptr;
  QLabel* slider_diff_ = nullptr;
  QTableWidget* slider_table_ = nullptr;
  QTableWidget* sweep_table_ = nullptr;
  QLabel* sweep_status_ = nullptr;
};

class TrainingScreen : public rp::dashboard::Screen {
 public:
  explicit TrainingScreen(QWidget* parent = nullptr);

  rp::dashboard::ScreenDescriptor descriptor() const override;
  QWidget* widget() override { return widget_; }
  void attach(const rp::dashboard::ScreenContext& ctx) override;
  void on_activated(const rp::dashboard::NavigationRequest& request) override;

 private:
  TrainingWidget* widget_ = nullptr;
};

}  // namespace rp::dashboard::training
