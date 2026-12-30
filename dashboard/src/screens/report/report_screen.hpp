#pragma once

// Qt 6 Widgets Report screen (#230) and Mutant Hunt workspace (#647):
// - Weekly Report tab: GET /metrics weekly report (markdown) + GET /workflows/check
// - Mutant Hunt tab: surviving mutant inspection + hand-written Python test runner

#include <QComboBox>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSplitter>
#include <QTabWidget>
#include <QTextBrowser>
#include <QVBoxLayout>
#include <QWidget>

#include <memory>
#include <vector>

#include "core/screen.h"
#include "report_model.hpp"
#include "ui/frame/screen_status_strip.hpp"

namespace rp::dashboard {
class ApiClient;
}

namespace rp::dashboard::report {

class ReportWidget : public QWidget {
  Q_OBJECT

 public:
  explicit ReportWidget(QWidget* parent = nullptr);
  ~ReportWidget() override;

  void set_api(ApiClient* api);
  void reload();
  void set_metrics(const Metrics& m);
  void set_workflow_check(const WorkflowCheck& c);
  const Metrics& metrics() const { return metrics_; }
  const WorkflowCheck& workflow_check() const { return check_; }

  QTabWidget* tabs() const { return tabs_; }
  void open_mutant_hunt_tab();

  MutantHuntSession& hunt_session() { return hunt_session_; }
  const MutantHuntSession& hunt_session() const { return hunt_session_; }

  bool load_mutant_file(const QString& path, QString* error_out = nullptr);
  void reset_builtin_mutants();
  void run_current_mutant_test();
  bool is_hunt_running() const { return hunt_running_; }

  // Accessors for offscreen GUI smoke tests.
  QListWidget* hunt_list() const { return hunt_list_; }
  QPlainTextEdit* hunt_original_view() const { return hunt_original_view_; }
  QPlainTextEdit* hunt_diff_view() const { return hunt_diff_view_; }
  QPlainTextEdit* hunt_test_editor() const { return hunt_test_editor_; }
  QPlainTextEdit* hunt_output_view() const { return hunt_output_view_; }
  QLabel* hunt_verdict_pill() const { return hunt_verdict_pill_; }
  QLabel* hunt_progress_label() const { return hunt_progress_label_; }
  QPushButton* hunt_run_button() const { return hunt_run_btn_; }
  QComboBox* hunt_filter_combo() const { return hunt_filter_; }

 signals:
  void hunt_run_finished(int challenge_index, int verdict);

 private:
  void build_ui();
  QWidget* build_weekly_report_tab();
  QWidget* build_mutant_hunt_tab();
  void render();
  void rebuild_hunt_list();
  void render_hunt_selection();
  void update_hunt_progress_ui();
  void open_mutant_file_dialog();
  void finish_hunt_run(int index,
                       MutantRunOutcome original,
                       MutantRunOutcome mutant);

  ApiClient* api_ = nullptr;
  Metrics metrics_{};
  WorkflowCheck check_{};
  bool loaded_ = false;

  QTabWidget* tabs_ = nullptr;

  // Weekly Report tab widgets
  QLabel* summary_ = nullptr;
  QLabel* ledger_line_ = nullptr;
  QLabel* check_badge_ = nullptr;
  QLabel* error_label_ = nullptr;
  rp::dashboard::common::ScreenStatusStrip* status_strip_ = nullptr;
  int in_flight_ = 0;
  QTextBrowser* markdown_ = nullptr;
  QListWidget* workflows_list_ = nullptr;

  // Mutant Hunt tab widgets
  MutantHuntSession hunt_session_{};
  QLabel* hunt_progress_label_ = nullptr;
  QProgressBar* hunt_progress_bar_ = nullptr;
  QLabel* hunt_load_status_ = nullptr;
  QComboBox* hunt_filter_ = nullptr;
  QListWidget* hunt_list_ = nullptr;
  QLabel* mutant_title_ = nullptr;
  QLabel* mutant_meta_ = nullptr;
  QLabel* mutant_status_pill_ = nullptr;
  QPlainTextEdit* hunt_original_view_ = nullptr;
  QPlainTextEdit* hunt_diff_view_ = nullptr;
  QPlainTextEdit* hunt_test_editor_ = nullptr;
  QPushButton* hunt_reset_stub_btn_ = nullptr;
  QPushButton* hunt_run_btn_ = nullptr;
  QLabel* hunt_verdict_pill_ = nullptr;
  QPlainTextEdit* hunt_output_view_ = nullptr;

  bool hunt_running_ = false;
  struct ActiveRun;
  std::unique_ptr<ActiveRun> active_run_;
};

class ReportScreen : public rp::dashboard::Screen {
 public:
  explicit ReportScreen(QWidget* parent = nullptr);

  rp::dashboard::ScreenDescriptor descriptor() const override;
  QWidget* widget() override { return widget_; }
  void attach(const rp::dashboard::ScreenContext& ctx) override;
  void on_activated(const rp::dashboard::NavigationRequest& request) override;
  std::vector<rp::dashboard::ScreenCommand> commands() override;

 private:
  ReportWidget* widget_ = nullptr;
  rp::dashboard::ScreenContext ctx_{};
};

}  // namespace rp::dashboard::report
