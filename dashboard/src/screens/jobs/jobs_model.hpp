#pragma once

// Qt-free C++17 model for the native Dashboard Job Queue screen (#222) and
// M-UX-27 (#557) unified read-only 4-source job list, waiting_for_history
// reconciliation, and 2x-validated advisory pre-GPU resource estimate.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rp::dashboard::jobs {

enum class JobFilter {
  All,
  Pending,
  Kept,
  Rejected
};

enum class StatusTone {
  Ok,
  Warn,
  Error
};

enum class JobProvider {
  ArtLab,
  Pipeline,
  Workbench,
  Research
};

std::string provider_key(JobProvider provider);
std::optional<JobProvider> parse_provider_key(std::string_view key);

struct ComfyProbeInfo {
  bool reachable = false;
  std::string batch_command;
};

struct JobRecord {
  std::string id;
  std::string workflow;
  std::string prompt;
  int64_t seed = 0;
  std::string asset_id;
  std::string status;
  std::string created;
  std::string note;
  int edit_count = 0;
  std::string image_sha256;
  int width = 0;
  int height = 0;
  bool has_image = false;
  std::optional<ComfyProbeInfo> comfy;
  std::optional<std::string> decision_at;
  std::optional<int> overseer_rating;

  std::string short_id() const { return id.size() > 8 ? id.substr(0, 8) : id; }
  std::string display_title() const { return !asset_id.empty() ? asset_id : workflow; }
  bool is_decided() const { return status == "kept" || status == "rejected"; }
};

struct CropEditParams {
  std::optional<int> x;
  std::optional<int> y;
  std::optional<int> w;
  std::optional<int> h;
  std::optional<int> rotate;  // 0, 90, 180, 270
};

struct WorkbenchJobRecord {
  std::string id;
  std::string kind;
  std::string name;
  std::string status;
  bool gpu = false;
  int gpu_slot = -1;
  int latest_step = -1;
  int checkpoint_count = 0;
  std::string created_at;
  std::string error;

  std::string short_id() const { return id.size() > 8 ? id.substr(0, 8) : id; }
  bool is_terminal() const {
    return status == "done" || status == "failed" || status == "cancelled";
  }
};

struct WorkbenchJobStream {
  std::vector<std::string> log_lines;
  std::vector<std::string> metric_lines;
  std::vector<std::string> checkpoint_paths;
  int next_log_seq = 0;
  int next_metric_seq = 0;
  int next_checkpoint_seq = 0;
};

// Logged peak run sample used to calibrate pre-GPU resource estimates.
struct PeakRunSample {
  std::string kind;
  double peak_vram_mib = 0.0;
  double estimated_vram_mib = 0.0;  // Optional prior estimate; <= 0 compares against calibrated median.
  double duration_s = 0.0;
};

// Advisory pre-GPU resource estimate. Hidden/removed automatically when <5 logged
// peak runs exist or when outside a 2x factor over 5 runs.
struct ResourceEstimate {
  bool visible = false;
  bool advisory = true;
  bool calibrated = false;
  bool within_2x = false;
  int sample_count = 0;
  double estimated_vram_mib = 0.0;
  double estimated_duration_s = 0.0;
  double max_ratio = 0.0;
  std::string removed_reason;

  std::string summary_text() const;
};

struct UnifiedJobRecord {
  std::string provider;       // "artlab", "pipeline", "workbench", "research"
  std::string native_id;      // Provider-native identifier
  std::string kind;
  std::string title;
  std::string native_status;
  std::string normalized_state;  // queued, waiting_gpu, running, waiting_for_history, done, failed, cancelled, lost
  bool can_cancel = false;
  bool can_retry = false;
  std::string cancel_endpoint;
  std::string retry_endpoint;
  std::string retry_payload_json;
  bool gpu = false;
  int gpu_slot = -1;
  double progress = -1.0;
  std::string created_at;
  std::string updated_at;
  std::string detail;
  std::string error;
  bool suspect = false;
  int history_polls_waited = 0;
  bool reconciled_from_history = false;
  std::optional<ResourceEstimate> resource_estimate;

  std::string composite_key() const { return provider + ":" + native_id; }
  std::string short_native_id() const {
    return native_id.size() > 8 ? native_id.substr(0, 8) : native_id;
  }
  bool is_pre_gpu() const {
    return normalized_state == "queued" || normalized_state == "waiting_gpu";
  }
  bool is_waiting_for_history() const { return normalized_state == "waiting_for_history"; }
  bool is_terminal() const {
    return normalized_state == "done" || normalized_state == "failed" ||
           normalized_state == "cancelled" || normalized_state == "lost";
  }
};

struct HistoryEntry {
  std::string provider;
  std::string native_id;
  std::string status;  // "done", "succeeded", "kept", "failed", etc.
  std::string error;
};

bool parse_workflows_json(std::string_view json,
                          std::vector<std::string>& out,
                          std::string* error_out = nullptr);
bool parse_jobs_list_json(std::string_view json,
                          std::vector<JobRecord>& out,
                          std::string* error_out = nullptr);
bool parse_job_json(std::string_view json, JobRecord& out, std::string* error_out = nullptr);
bool parse_workbench_jobs_json(std::string_view json,
                               std::vector<WorkbenchJobRecord>& out,
                               std::string* error_out = nullptr);
bool parse_workbench_job_detail_json(std::string_view json,
                                     WorkbenchJobRecord& out,
                                     WorkbenchJobStream& stream_out,
                                     std::string* error_out = nullptr);

// M-UX-27 unified 4-source parsers, join/reconciliation, and 2x estimate validation.
bool parse_artlab_unified_json(std::string_view json,
                               std::vector<UnifiedJobRecord>& out,
                               std::string* error_out = nullptr);
bool parse_pipeline_unified_json(std::string_view json,
                                 std::vector<UnifiedJobRecord>& out,
                                 std::string* error_out = nullptr);
bool parse_workbench_unified_json(std::string_view json,
                                  std::vector<UnifiedJobRecord>& out,
                                  std::string* error_out = nullptr);
bool parse_research_unified_json(std::string_view json,
                                 std::vector<UnifiedJobRecord>& out,
                                 std::string* error_out = nullptr);
bool parse_unified_jobs_json(std::string_view json,
                             std::vector<UnifiedJobRecord>& out,
                             std::string* error_out = nullptr);

std::vector<UnifiedJobRecord> unified_from_artlab(const std::vector<JobRecord>& jobs);
std::vector<UnifiedJobRecord> unified_from_workbench(const std::vector<WorkbenchJobRecord>& runs);

ResourceEstimate calibrate_resource_estimate(std::string_view kind,
                                             const std::vector<PeakRunSample>& samples);

std::vector<UnifiedJobRecord> join_and_reconcile_jobs(
    const std::vector<UnifiedJobRecord>& prior,
    const std::vector<UnifiedJobRecord>& incoming,
    const std::vector<HistoryEntry>& history_entries = {},
    const std::vector<PeakRunSample>& peak_samples = {},
    const std::vector<std::string>& offline_providers = {},
    int max_wait_polls = 5);

std::vector<UnifiedJobRecord> filter_unified_jobs(const std::vector<UnifiedJobRecord>& jobs,
                                                  std::string_view provider_filter,
                                                  std::string_view state_filter,
                                                  std::string_view query);

StatusTone classify_job_status(std::string_view status);
std::vector<JobRecord> filter_jobs(const std::vector<JobRecord>& jobs,
                                   JobFilter status_filter,
                                   std::string_view query);
// Visible-row readout for the queue list. Filtering copies records; it does
// not change the source job id used by Keep and Reject.
std::string format_showing_count(std::size_t shown, std::size_t total);

// Request JSON builders matching control/src/artlab/jobs.py, control/src/server/ & control/src/dashboard/api/.
std::string build_create_job_payload(const std::string& workflow,
                                     const std::string& prompt,
                                     int64_t seed,
                                     const std::string& asset_id);
std::string build_edit_job_payload(const CropEditParams& params);
std::string build_rating_payload(int overseer_rating, const std::string& note);
std::string build_decision_payload(const std::string& decision, const std::string& note);
std::string build_workbench_job_payload(const std::string& kind,
                                        const std::string& name,
                                        bool gpu,
                                        int gpu_slot,
                                        bool dry_run,
                                        const std::vector<std::string>& overrides);

}  // namespace rp::dashboard::jobs
