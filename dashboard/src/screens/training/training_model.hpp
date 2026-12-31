// Qt-free core for the native dashboard Training screen (#229).
// Ports the data handling of dashboard/src/screens/Training.tsx: the pinned
// plan (GET /training), network plans (GET /training/networks) and the
// one-level dataset browser (GET /browse?path=).
#pragma once

#include <string>
#include <vector>

namespace rp::dashboard::training {

struct TrainingPlan {
  std::string output_name;
  int resolution = 0;
  int epochs = 0;
  int repeats = 0;
  std::string checkpoint_key;
  bool checkpoint_present = false;
  std::string sd_scripts_commit;
  bool trainer_present = false;
  std::string dataset_dir;
  bool dataset_present = false;
  std::string command;
  std::vector<std::string> notes;
};

struct NetworkVariant {
  std::string id;
  std::string module;
  bool available = false;
  int dim = 0;
  int alpha = 0;
  std::string command;
  std::string reason;
  std::string note;
};

struct BrowseResult {
  std::string path;
  std::vector<std::string> directories;
  std::vector<std::string> images;
};

struct WorkbenchLogLine {
  int seq = 0;
  std::string stream;
  std::string line;
};

struct WorkbenchMetricPoint {
  int seq = 0;
  int step = -1;
  std::string summary;
};

struct WorkbenchCheckpoint {
  int seq = 0;
  int step = -1;
  std::string path;
};

struct WorkbenchRunSummary {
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
};

struct WorkbenchRunDetail {
  WorkbenchRunSummary summary;
  std::vector<WorkbenchLogLine> logs;
  std::vector<WorkbenchMetricPoint> metrics;
  std::vector<WorkbenchCheckpoint> checkpoints;
  int next_log_seq = 0;
  int next_metric_seq = 0;
  int next_checkpoint_seq = 0;
};

bool parse_training_plan_json(const std::string& body, TrainingPlan& out);
bool parse_networks_json(const std::string& body, std::vector<NetworkVariant>& out);
bool parse_browse_json(const std::string& body, BrowseResult& out);
bool parse_workbench_runs_json(const std::string& body, std::vector<WorkbenchRunSummary>& out);
bool parse_workbench_run_detail_json(const std::string& body, WorkbenchRunDetail& out);
std::string build_workbench_launch_payload(const std::string& kind,
                                           const std::string& name,
                                           bool gpu,
                                           int gpu_slot,
                                           bool dry_run,
                                           const std::vector<std::string>& overrides);
bool is_terminal_run_status(const std::string& status);

// "/browse?path=<url-encoded>"; an empty path lists the home directory.
std::string browse_url(const std::string& path);

// Web path join: strip one trailing slash from base, then append "/name".
std::string join_browse_path(const std::string& base, const std::string& name);

// Saved checkpoint samples only. Nothing here renders a new image.
struct SavedSample {
  int epoch = -1;
  int step = -1;
  double wall_time = -1;
  std::string prompt;
  std::string prompt_revision;
  std::string seed;
  std::string strength;
  std::string model_context;
  std::string path;
};

struct SampleRun {
  std::string id;
  std::string name;
  std::vector<SavedSample> samples;
};

struct SampleKey {
  int epoch = -1;
  std::string prompt;
  std::string prompt_revision;
  std::string seed;
  std::string strength;
  std::string model_context;
};

struct SampleCell {
  bool present = false;
  SavedSample sample;
};

struct SamplePair {
  SampleKey key;
  SampleCell left;
  SampleCell right;
};

struct SampleGrid {
  std::vector<int> epochs;
  std::vector<SamplePair> pairs;
  int matched = 0;
  int unmatched = 0;
};

struct SliderSide {
  bool has_sample = false;
  int sample_count = 0;
  std::string status;
};

struct SliderView {
  int step = -1;
  SliderSide left;
  SliderSide right;
  std::string diff_from_base;
};

struct SweepColumn {
  std::string id;
  std::string value;
};

struct SweepGrid {
  std::string changed;
  std::vector<SweepColumn> columns;
  std::vector<SampleKey> rows;
  std::vector<std::vector<SampleCell>> cells;
};

struct CompareFixture {
  std::vector<SampleRun> runs;
  SweepGrid sweep;
  bool has_sweep = false;
};

// First, nearest-to-median and last saved epochs. Ties go to the earlier epoch.
// Two saved epochs give two rows; one gives one.
std::vector<int> landmark_epochs(std::vector<int> saved);

SampleKey sample_key(const SavedSample& sample);
bool same_sample_key(const SampleKey& a, const SampleKey& b);
std::string sample_key_label(const SampleKey& key);

bool parse_sample_run_json(const std::string& body, SampleRun& out);
bool parse_compare_fixture_json(const std::string& body, CompareFixture& out);

SampleGrid build_sample_grid(const SampleRun& left, const SampleRun& right);
std::vector<int> union_sample_steps(const SampleRun& left, const SampleRun& right);
SliderView slider_at_step(const SampleRun& left, const SampleRun& right, int step,
                          const std::string& base_id);
SweepGrid build_sweep_grid(const std::string& changed, const std::vector<SampleRun>& children,
                           const std::vector<std::string>& values);

}  // namespace rp::dashboard::training
