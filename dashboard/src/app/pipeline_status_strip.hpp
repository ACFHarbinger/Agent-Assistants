#pragma once

// The job strip: one line for the work in progress (pipeline jobs and workbench runs) with
// its progress, a button that stops it, and a button that opens the list of every job
// (app/job_list_panel.hpp). With nothing in progress and images waiting for review it says so,
// with one button to the Job Queue. Hidden while the list is empty. The rows are
// core/job_list.hpp's. Began as the /jobs/pipeline strip (#600), hence the name.

#include <QFrame>
#include <QPointer>
#include <QString>

#include <set>
#include <string>
#include <vector>

#include "core/job_list.hpp"

class QProgressBar;
class QPushButton;

namespace rp::dashboard {

class ApiClient;
class ElidedLabel;
class JobListPanel;

class PipelineStatusStrip : public QFrame {
  Q_OBJECT

 public:
  explicit PipelineStatusStrip(QWidget* parent = nullptr);

  void set_api_client(ApiClient* api) { api_ = api; }
  // Asks the server for the pipeline jobs and, when it is due, for the review queue.
  void refresh();

  // A reply's body, from refresh() or from whoever asked: the window asks for the workbench
  // runs anyway, for its Jobs pill.
  void apply_pipeline_jobs_json(const std::string& raw_body);
  void apply_workbench_runs_json(const std::string& raw_body);
  void apply_generation_jobs_json(const std::string& raw_body);

  // The whole list, in order: work in progress, then the review queue.
  const std::vector<JobListRow>& rows() const { return rows_; }
  QString summary_text() const;
  // Stops the job the strip shows.
  QPushButton* stop_button() const { return stop_btn_; }
  QPushButton* list_button() const { return list_btn_; }
  // Opens the Job Queue. Shown in place of the two above while the strip's line is what
  // waits for review.
  QPushButton* open_button() const { return open_btn_; }
  // Null until the list was opened once.
  JobListPanel* list_panel() const { return panel_; }
  // Opens the list above `anchor`, its right edge on the anchor's. With no anchor that is
  // the strip's own button, or the window's bottom corner while the strip is hidden (the Jobs
  // pill opens the list then).
  void show_list(QWidget* anchor = nullptr);
  // The window says when the Job Queue screen is the open one. Its count is then asked for at
  // every refresh, as while the list is open: someone is working through it. At once, too.
  void set_review_queue_watched(bool watched);
  bool review_queue_watched() const { return queue_watched_; }

 signals:
  void open_screen_requested(const QString& screen_id);
  void jobs_changed(int active_count);

 private:
  void rebuild();
  void stop(const QString& stop_path);
  void ask_review_queue();
  void place_list();

  ApiClient* api_ = nullptr;
  std::vector<JobListRow> pipeline_;
  std::vector<JobListRow> workbench_;
  std::vector<JobListRow> generation_;
  std::vector<JobListRow> rows_;
  // Stops asked for here that the server's list does not show yet.
  std::set<std::string> stops_asked_;
  bool poll_in_flight_ = false;
  bool queue_in_flight_ = false;
  int queue_due_ = 0;  // refreshes left before the review queue is asked for while nobody works on it
  bool queue_watched_ = false;

  ElidedLabel* summary_label_ = nullptr;
  QProgressBar* progress_bar_ = nullptr;
  QPushButton* stop_btn_ = nullptr;
  QPushButton* list_btn_ = nullptr;
  QPushButton* open_btn_ = nullptr;
  JobListPanel* panel_ = nullptr;
  QPointer<QWidget> anchor_;
};

}  // namespace rp::dashboard
