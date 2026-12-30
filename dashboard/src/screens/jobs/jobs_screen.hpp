#pragma once

// Qt 6 Widgets Job Queue screen (#222) and M-UX-27 (#557) unified 4-source
// read-only job list, capability-gated Cancel/Retry, waiting_for_history,
// and 2x-validated advisory pre-GPU resource estimate.

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QList>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QWidget>

#include <functional>
#include <set>
#include <string>
#include <vector>

#include "jobs_model.hpp"
#include "ui/frame/layout_store.hpp"
#include "ui/frame/screen_status_strip.hpp"
#include "net/api_link.hpp"

#include "core/screen.h"

namespace rp::dashboard::jobs {

class JobQueueWidget : public QWidget {
  Q_OBJECT

 public:
  explicit JobQueueWidget(QWidget* parent = nullptr);

  void set_api_client(rp::dashboard::ApiClient* api) { api_.use(api); }
  void set_status_callback(std::function<void(const std::string&)> cb);

  void reload();
  void probe_comfy_now() { probe_comfy(); }
  void set_workflows(const std::vector<std::string>& workflows);
  void set_jobs(const std::vector<JobRecord>& jobs);
  void select_job(const std::string& job_id);

  // M-UX-27 unified 4-source API for live polls & deterministic tests.
  void set_unified_sources(const std::vector<UnifiedJobRecord>& artlab,
                           const std::vector<UnifiedJobRecord>& pipeline,
                           const std::vector<UnifiedJobRecord>& workbench,
                           const std::vector<UnifiedJobRecord>& research,
                           const std::vector<HistoryEntry>& history = {},
                           const std::vector<PeakRunSample>& peak_samples = {},
                           const std::vector<std::string>& offline_providers = {});
  void set_peak_samples(const std::vector<PeakRunSample>& samples);
  void reconcile_late_history(const std::vector<HistoryEntry>& history);

  const std::vector<JobRecord>& jobs() const { return jobs_; }
  const std::vector<WorkbenchJobRecord>& workbench_jobs() const { return wb_jobs_; }
  const std::vector<UnifiedJobRecord>& unified_jobs() const { return unified_jobs_; }
  QTableWidget* unified_table() const { return unified_table_; }
  QString unified_estimate_summary() const;
  const std::string& selected_job_id() const { return selected_id_; }
  void reset_layout_state();
  QSplitter* splitter() const { return splitter_; }
  JobFilter current_status_filter() const { return filter_; }
  QString current_search_filter() const;
  QString current_sort_order() const;
  void set_filters_and_sort(JobFilter filter, const QString& search, const QString& sort_order);
  QSize minimumSizeHint() const override;

 signals:
  void jobs_loaded(int count);
  void workflows_loaded(int count);
  void unified_jobs_updated(int count);
  void error_occurred(const QString& message);

 private:
  void build_ui();
  void refresh_list();
  void refresh_selected_panel();
  void load_selected_image();
  void post_json(const QString& path,
                 const std::string& json_body,
                 std::function<void(const QByteArray&)> on_ok);
  void upload_png_file();
  void apply_edit();
  void undo_edit();
  void keep_selected();
  void reject_selected();
  void probe_comfy();
  void queue_job();
  void load_workbench_jobs();
  void load_pipeline_jobs();
  void load_research_jobs();
  void rebuild_unified_jobs(const std::vector<HistoryEntry>& history = {});
  void refresh_unified_table();
  void cancel_unified_job(const std::string& composite_key);
  void retry_unified_job(const std::string& composite_key);
  void refresh_workbench_list();
  void poll_selected_workbench_job(bool reset_cursors);
  void launch_workbench_job();
  void stop_selected_workbench_job();
  void set_feedback(const QString& msg, bool is_error);
  const JobRecord* find_selected() const;
  void move_job_selection(int delta);
  void sync_queue_status(int shown, int total);
  void complete_fetch_leg();
  bool eventFilter(QObject* watched, QEvent* event) override;

  rp::dashboard::ApiLink api_{this};
  std::function<void(const std::string&)> status_cb_;

  std::vector<std::string> workflows_;
  std::vector<JobRecord> jobs_;
  std::vector<WorkbenchJobRecord> wb_jobs_;
  std::vector<UnifiedJobRecord> src_artlab_;
  std::vector<UnifiedJobRecord> src_pipeline_;
  std::vector<UnifiedJobRecord> src_workbench_;
  std::vector<UnifiedJobRecord> src_research_;
  std::vector<UnifiedJobRecord> unified_jobs_;
  std::vector<PeakRunSample> peak_samples_;
  std::set<std::string> offline_providers_;
  std::set<std::string> pending_actions_;

  std::string selected_id_;
  std::string selected_wb_id_;
  int wb_log_seq_ = 0;
  int wb_metric_seq_ = 0;
  int wb_ckpt_seq_ = 0;
  JobFilter filter_ = JobFilter::All;

  // Left: Queue form.
  QComboBox* workflow_combo_ = nullptr;
  QLineEdit* asset_edit_ = nullptr;
  QSpinBox* seed_spin_ = nullptr;
  QPlainTextEdit* prompt_edit_ = nullptr;
  QPushButton* queue_btn_ = nullptr;
  QLabel* feedback_label_ = nullptr;
  rp::dashboard::common::ScreenStatusStrip* status_strip_ = nullptr;
  int in_flight_ = 0;

  // Middle: Jobs list.
  // Form, list and selected job, before a person moves them.
  const QList<int> kColumnWidths{330, 440, 330};
  QSplitter* splitter_ = nullptr;
  QLabel* jobs_count_label_ = nullptr;
  QComboBox* filter_combo_ = nullptr;
  QComboBox* sort_combo_ = nullptr;
  QLineEdit* search_edit_ = nullptr;
  QListWidget* jobs_list_ = nullptr;
  bool restoring_layout_ = false;

  // Right: Selected job inspector.
  QWidget* detail_panel_ = nullptr;
  QLabel* empty_detail_label_ = nullptr;
  QLabel* selected_header_ = nullptr;
  QLabel* selected_meta_ = nullptr;
  QLabel* preview_label_ = nullptr;
  QPushButton* upload_btn_ = nullptr;
  QLineEdit* crop_x_ = nullptr;
  QLineEdit* crop_y_ = nullptr;
  QLineEdit* crop_w_ = nullptr;
  QLineEdit* crop_h_ = nullptr;
  QComboBox* rotate_combo_ = nullptr;
  QSpinBox* rating_spin_ = nullptr;
  QPlainTextEdit* note_edit_ = nullptr;
  QPushButton* keep_btn_ = nullptr;
  QPushButton* reject_btn_ = nullptr;
  QPushButton* probe_btn_ = nullptr;
  QLabel* comfy_output_ = nullptr;

  // Bottom: Tabbed Unified 4-Source Queue + Workbench L2 Runs.
  QTabWidget* bottom_tabs_ = nullptr;
  QComboBox* unified_provider_combo_ = nullptr;
  QComboBox* unified_state_combo_ = nullptr;
  QLabel* unified_status_label_ = nullptr;
  QLabel* unified_estimate_label_ = nullptr;
  QTableWidget* unified_table_ = nullptr;

  QComboBox* wb_kind_combo_ = nullptr;
  QLineEdit* wb_name_edit_ = nullptr;
  QCheckBox* wb_gpu_check_ = nullptr;
  QSpinBox* wb_slot_spin_ = nullptr;
  QCheckBox* wb_dry_run_check_ = nullptr;
  QListWidget* wb_runs_list_ = nullptr;
  QPlainTextEdit* wb_logs_view_ = nullptr;
  QListWidget* wb_metrics_list_ = nullptr;
  QListWidget* wb_ckpts_list_ = nullptr;
  QTimer* wb_poll_timer_ = nullptr;
};

class JobQueueScreen : public rp::dashboard::Screen {
 public:
  explicit JobQueueScreen(QWidget* parent = nullptr);

  rp::dashboard::ScreenDescriptor descriptor() const override;
  QWidget* widget() override { return widget_; }
  void attach(const rp::dashboard::ScreenContext& ctx) override;
  void on_activated(const rp::dashboard::NavigationRequest& request) override;
  std::vector<rp::dashboard::ScreenCommand> commands() override;
  void on_layout_reset() override;

 private:
  JobQueueWidget* widget_ = nullptr;
};

}  // namespace rp::dashboard::jobs
