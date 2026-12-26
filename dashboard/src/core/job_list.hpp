#pragma once

// The list behind the job strip: one row for each pipeline job and workbench run that is
// still going, and one for the generation jobs that wait for review. Qt-free.

#include <string>
#include <string_view>
#include <vector>

namespace rp::dashboard {

enum class JobSource { kPipeline, kWorkbench, kGeneration };

struct JobListRow {
  JobSource source = JobSource::kPipeline;
  std::string id;          // the job's or run's id; empty for the generation row
  std::string title;       // the job's kind ("Extract"), a run's name, or "Job Queue"
  std::string state;       // as the server says it, in lower case; empty for the generation row
  double progress = -1.0;  // 0..1 when known, below 0 when not
  std::string detail;      // the server's status line, or "3 waiting for review"
  std::string screen;      // the screen that shows it; empty when none does
  std::string stop_path;   // POST here to stop it; empty when the server has no way to
  std::string stop_label;  // "Cancel" or "Stop"
  bool stopping = false;   // a stop was asked for and has not finished
};

// Rows from GET /jobs/pipeline: the jobs that have not ended.
std::vector<JobListRow> pipeline_job_rows(std::string_view json);
// Rows from GET /workbench/runs: the runs that are running or wait to run.
std::vector<JobListRow> workbench_run_rows(std::string_view json);
// From GET /jobs: one row when generation jobs wait for review, none otherwise.
std::vector<JobListRow> generation_queue_rows(std::string_view json);

// The whole list: what runs, then what waits to run, then the review queue. Inside each,
// pipeline jobs come before workbench runs and keep the order the server gave.
std::vector<JobListRow> job_list_rows(const std::vector<JobListRow>& pipeline,
                                      const std::vector<JobListRow>& workbench,
                                      const std::vector<JobListRow>& generation);

// True for a row that waits to run (queued, waiting for a GPU), false for one that runs.
bool waits_to_run(const JobListRow& row);

// How many rows are work in progress: pipeline jobs and workbench runs.
int active_job_count(const std::vector<JobListRow>& rows);

// What a row says after its title: its state, the percent when known, the server's line.
std::string job_row_status(const JobListRow& row);

// The text of a row's stop button: its label, or what is under way once a stop was asked for.
// Empty for a row nothing stops.
std::string stop_button_text(const JobListRow& row);

// The strip's one line: the first row of work in progress and how many more there are, or,
// with nothing in progress, what waits for review. Empty when the list is.
std::string job_strip_summary(const std::vector<JobListRow>& rows);

// The screen that shows a pipeline job of this kind, or "" when none does.
std::string screen_for_pipeline_kind(std::string_view kind);

}  // namespace rp::dashboard
