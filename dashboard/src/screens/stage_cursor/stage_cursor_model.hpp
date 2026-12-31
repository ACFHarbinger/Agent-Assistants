#pragma once

// Qt-free core for the Stage Cursor screen (#556 / M-UX-26 first slice).
// Alignment is tested before any overlay is drawn. Cached nodes stay cached.
// Intervals with no device sample are marked unsampled. One cursor per run.

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/json/json_lite.hpp"

namespace rp::dashboard::stage_cursor {

inline constexpr double kAlignTolerancePx = 1.0;

struct CoordinateRecord {
  int width = 0;
  int height = 0;
  std::string convention = "edge";
  double crop_x = 0.0;
  double crop_y = 0.0;
  std::optional<double> crop_w;
  std::optional<double> crop_h;
  std::optional<double> scale;
  int pad_left = 0;
  int pad_top = 0;
  int pad_right = 0;
  int pad_bottom = 0;
  std::string colour_space = "srgb";
  std::string dtype = "uint8";
  double value_min = 0.0;
  double value_max = 255.0;
  std::string parent_hash;
  bool nonlinear = false;
  bool has_transform = true;
};

struct AlignmentResult {
  bool ok = false;
  std::string reason;
  double max_error_px = 0.0;
};

struct StageRow {
  std::string stage_id;
  std::string pipeline;
  std::string node_id;
  std::string preview;
  std::string parent_id;
  bool cached = false;
  std::optional<double> start_ms;
  std::optional<double> end_ms;
  CoordinateRecord coords;
};

struct TimingMark {
  std::string mark;         // cached | timed | incomplete
  std::string sample_mark;  // sampled | unsampled | empty
  int sample_count = 0;
  std::optional<double> duration_ms;
};

struct StageManifest {
  std::string schema;
  std::string run_id;
  std::string pipeline;
  std::vector<StageRow> stages;
  std::vector<double> samples;
};

CoordinateRecord parse_coords(const json_lite::Value& raw);
bool parse_manifest(const json_lite::Value& root, StageManifest& out);
std::vector<double> parse_samples(const json_lite::Value& root);

AlignmentResult alignment_test(const CoordinateRecord& coords);
AlignmentResult check_codex_fixture();
std::string overlay_mode(const CoordinateRecord& left, const CoordinateRecord& right);

TimingMark mark_timing(const StageRow& stage, const std::vector<double>& sample_times_ms);

// Process-wide store: one cursor per run_id, shared by every open view.
class RunCursorStore {
 public:
  double cursor(const std::string& run_id) const;
  void open_view(const std::string& run_id, const std::string& view_id);
  void close_view(const std::string& run_id, const std::string& view_id);
  void move(const std::string& run_id, double t_ms);
  std::map<std::string, double> view_times(const std::string& run_id) const;

 private:
  std::map<std::string, double> cursors_;
  std::map<std::string, std::map<std::string, double>> views_;
};

RunCursorStore& shared_cursors();

}  // namespace rp::dashboard::stage_cursor
