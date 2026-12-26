#include "core/job_list.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <initializer_list>

#include "core/json/json_lite.hpp"
#include "core/json/json_util.hpp"
#include "core/status_bar_model.hpp"

namespace rp::dashboard {

namespace {

using json_lite::Value;

std::string lower(std::string_view text) {
  std::string out(text);
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

// The list of jobs or runs in a reply: the reply itself, or what one of `keys` holds.
const Value* list_in(const Value& root, std::initializer_list<const char*> keys) {
  if (root.is_array()) return &root;
  if (!root.is_object()) return nullptr;
  for (const char* key : keys) {
    if (const Value* list = root.find(key); list != nullptr && list->is_array()) return list;
  }
  return nullptr;
}

// A pipeline job the supervisor will not move again.
bool pipeline_ended(const std::string& state) {
  for (const char* word : {"succeeded", "failed", "cancelled", "canceled", "interrupted", "done"}) {
    if (state == word) return true;
  }
  return false;
}

// At most 1. Below zero when the server gave no number, or gave a negative one for "not
// known yet".
double progress_of(const Value& item) {
  const Value* progress = item.find("progress");
  if (progress == nullptr || !progress->is_number()) return -1.0;
  return std::min(progress->double_val, 1.0);
}

std::string with_capital(std::string word) {
  if (!word.empty()) word[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(word[0])));
  return word;
}

// A state as a person reads it. Only one of the server's words is not plain already.
std::string state_words(const std::string& state) {
  return state == "waiting_gpu" ? std::string("waiting for a GPU") : state;
}

bool in_progress(const JobListRow& row) { return row.source != JobSource::kGeneration; }

}  // namespace

std::string screen_for_pipeline_kind(std::string_view kind) {
  const std::string k = lower(kind);
  if (k == "crawl" || k == "extract" || k == "stitch") return k;
  if (k == "frames") return "extract";  // the older name of an extract job
  return {};
}

std::vector<JobListRow> pipeline_job_rows(std::string_view json) {
  std::vector<JobListRow> rows;
  Value root;
  if (!json_lite::parse(json, root)) return rows;
  const Value* list = list_in(root, {"jobs"});
  if (list == nullptr) return rows;
  for (const Value& item : list->arr_val) {
    if (!item.is_object()) continue;
    JobListRow row;
    row.source = JobSource::kPipeline;
    row.id = item.string_or("id");
    row.state = lower(item.string_or("state"));
    if (row.state.empty()) row.state = "queued";  // not started yet
    if (row.id.empty() || pipeline_ended(row.state)) continue;
    const std::string kind = lower(item.string_or("kind"));
    row.title = kind.empty() ? std::string("Pipeline job") : with_capital(kind);
    row.progress = progress_of(item);
    row.detail = item.string_or("status_text");
    row.screen = screen_for_pipeline_kind(kind);
    row.stop_path = "/jobs/pipeline/" + json_util::url_encode(row.id) + "/cancel";
    row.stop_label = "Cancel";
    row.stopping = row.state == "cancelling";
    rows.push_back(std::move(row));
  }
  return rows;
}

std::vector<JobListRow> workbench_run_rows(std::string_view json) {
  std::vector<JobListRow> rows;
  Value root;
  if (!json_lite::parse(json, root)) return rows;
  const Value* list = list_in(root, {"runs", "jobs"});
  if (list == nullptr) return rows;
  for (const Value& item : list->arr_val) {
    if (!item.is_object()) continue;
    JobListRow row;
    row.source = JobSource::kWorkbench;
    row.id = item.string_or("id");
    row.state = lower(item.string_or("status"));
    if (row.id.empty() || !(is_running_status(row.state) || is_queued_status(row.state))) continue;
    const std::string name = item.string_or("name");
    row.title = name.empty() ? row.id : name;
    row.progress = progress_of(item);
    row.screen = "jobs";  // Job Queue lists the runs; the Workbench screen builds graphs
    row.stop_path = "/workbench/runs/" + json_util::url_encode(row.id) + "/stop";
    row.stop_label = "Stop";
    row.stopping = row.state == "stopping";
    rows.push_back(std::move(row));
  }
  return rows;
}

std::vector<JobListRow> generation_queue_rows(std::string_view json) {
  Value root;
  if (!json_lite::parse(json, root)) return {};
  const Value* list = list_in(root, {"jobs"});
  if (list == nullptr) return {};
  int waiting = 0;
  for (const Value& item : list->arr_val) {
    if (item.is_object() && lower(item.string_or("status")) == "pending") ++waiting;
  }
  if (waiting == 0) return {};
  JobListRow row;
  row.source = JobSource::kGeneration;
  row.title = "Job Queue";
  row.detail = std::to_string(waiting) + " waiting for review";
  row.screen = "jobs";
  return {row};
}

bool waits_to_run(const JobListRow& row) { return is_queued_status(row.state); }

std::vector<JobListRow> job_list_rows(const std::vector<JobListRow>& pipeline,
                                      const std::vector<JobListRow>& workbench,
                                      const std::vector<JobListRow>& generation) {
  std::vector<JobListRow> rows;
  rows.reserve(pipeline.size() + workbench.size() + generation.size());
  for (const bool waiting : {false, true}) {
    for (const auto* source : {&pipeline, &workbench}) {
      for (const JobListRow& row : *source) {
        if (waits_to_run(row) == waiting) rows.push_back(row);
      }
    }
  }
  rows.insert(rows.end(), generation.begin(), generation.end());
  return rows;
}

int active_job_count(const std::vector<JobListRow>& rows) {
  return static_cast<int>(std::count_if(rows.begin(), rows.end(), in_progress));
}

std::string job_row_status(const JobListRow& row) {
  std::string text = state_words(row.state);
  if (row.progress >= 0.0) text += " " + std::to_string(std::lround(row.progress * 100.0)) + "%";
  if (!row.detail.empty()) text += (text.empty() ? "" : " · ") + row.detail;
  return text;
}

std::string stop_button_text(const JobListRow& row) {
  if (!row.stopping) return row.stop_label;
  return row.stop_label == "Cancel" ? "Cancelling…" : "Stopping…";
}

std::string job_strip_summary(const std::vector<JobListRow>& rows) {
  if (rows.empty()) return {};
  const auto first = std::find_if(rows.begin(), rows.end(), in_progress);
  const JobListRow& lead = first == rows.end() ? rows.front() : *first;  // else: what waits for review
  std::string text = lead.title + ": " + job_row_status(lead);
  const int more = active_job_count(rows) - 1;
  if (more > 0) text += " (+" + std::to_string(more) + " more)";
  return text;
}

}  // namespace rp::dashboard
