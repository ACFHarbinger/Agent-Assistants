#pragma once

// Qt-free core for the native Stats screen (#230) and Colour Study (#648):
// - GET /stats report parsing, win-rate formatting, and POST /stats/ingest
// - HITL Colour Study: sRGB/HSV/OKLab/CIE76 math, deterministic k-means palette
//   extraction, blind study session state, and directional eye-bias metrics.

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/json/json_lite.hpp"

namespace rp::dashboard::stats {

struct CardCount {
  std::string id;
  int64_t count = 0;
};

struct BandCount {
  int64_t band = 0;
  int64_t count = 0;
};

struct EncounterRow {
  std::string id;
  int64_t wins = 0;
  int64_t losses = 0;
};

struct BenchmarkRow {
  std::string name;
  double games_per_min = 0.0;
  int64_t lines = 0;
  std::string verdict;
  std::string source;
};

struct StatsReport {
  int64_t events = 0;
  int64_t runs = 0;
  int64_t wins = 0;
  int64_t losses = 0;
  int64_t fights = 0;
  std::optional<double> win_rate;
  std::vector<CardCount> cards;
  std::vector<BandCount> bands;
  std::vector<EncounterRow> encounters;
  int64_t rejected_lines = 0;
  std::string source;
  std::vector<BenchmarkRow> benchmarks;
  std::string disclaimer;
};

// Parses the GET /stats JSON body. Returns false when the body is not an object.
bool parse_stats_report(const json_lite::Value& root, StatsReport& out);

// "83.3%" for 0.833…, "no finished runs" for null.
std::string format_win_rate(const std::optional<double>& rate);

// "42%" for an encounter with wins+losses > 0, "—" otherwise.
std::string format_encounter_rate(int64_t wins, int64_t losses);

// POST /stats/ingest payload: {"text": ...} or {"path": ...}; empty when both blank.
json_lite::Value build_ingest_payload(const std::string& text, const std::string& path);

// ---------------------------------------------------------------------------
// HITL Colour Study (#648)
// ---------------------------------------------------------------------------

inline constexpr int kColourStudySwatches = 5;

struct RgbColor {
  uint8_t r = 0;
  uint8_t g = 0;
  uint8_t b = 0;
};

inline bool operator==(const RgbColor& a, const RgbColor& b) {
  return a.r == b.r && a.g == b.g && a.b == b.b;
}

inline bool operator!=(const RgbColor& a, const RgbColor& b) { return !(a == b); }

struct HsvColor {
  double h = 0.0;  // [0, 360)
  double s = 0.0;  // [0, 100]
  double v = 0.0;  // [0, 100]
};

struct LabColor {
  double L = 0.0;
  double a = 0.0;
  double b = 0.0;
};

struct OkLchColor {
  double L = 0.0;      // [0, 1]
  double C = 0.0;      // ~[0, 0.4]
  double h_deg = 0.0;  // [0, 360)
};

HsvColor rgb_to_hsv(RgbColor rgb);
RgbColor hsv_to_rgb(HsvColor hsv);
LabColor rgb_to_oklab(RgbColor rgb);
OkLchColor oklab_to_oklch(LabColor oklab);
LabColor rgb_to_cielab(RgbColor rgb);

double delta_e_cie76(RgbColor a, RgbColor b);
double oklab_distance(RgbColor a, RgbColor b);
double delta_e_oklab(RgbColor a, RgbColor b);  // 100.0 * oklab_distance(a, b)
double signed_hue_delta_deg(double user_h_deg, double target_h_deg);
std::string format_hex(RgbColor rgb);

struct StudySwatchTarget {
  std::string role;
  RgbColor color;
};

struct ColourStudyPack {
  std::string id;
  std::string title;
  std::string subtitle;
  std::string scene_kind;
  std::vector<StudySwatchTarget> swatches;
};

const std::vector<ColourStudyPack>& builtin_colour_study_packs();

// Deterministic OKLab k-means palette extraction sorted darkest -> lightest.
std::vector<StudySwatchTarget> extract_palette_kmeans(const std::vector<RgbColor>& pixels,
                                                      int k = kColourStudySwatches);

struct SwatchDelta {
  std::string role;
  RgbColor user_rgb;
  RgbColor target_rgb;
  double delta_e_cie76 = 0.0;
  double delta_e_oklab = 0.0;
  double oklab_raw = 0.0;
  double hue_shift_deg = 0.0;
  bool hue_meaningful = false;
  double chroma_delta = 0.0;  // user HSV S - target HSV S (percentage points)
  double value_delta = 0.0;   // (user OKLab L - target OKLab L) * 100
  double accuracy_pct = 0.0;
};

struct StudyEvaluation {
  double mean_delta_e_cie76 = 0.0;
  double max_delta_e_cie76 = 0.0;
  double mean_delta_e_oklab = 0.0;
  double overall_accuracy_pct = 0.0;
  double mean_hue_shift_deg = 0.0;
  bool hue_bias_meaningful = false;
  double mean_chroma_delta = 0.0;
  double mean_value_delta = 0.0;
  std::string bias_summary;
  std::vector<SwatchDelta> swatches;
};

struct StudyHistoryEntry {
  int round_number = 0;
  std::string study_title;
  double overall_accuracy_pct = 0.0;
  double mean_delta_e_cie76 = 0.0;
  double mean_delta_e_oklab = 0.0;
  double mean_hue_shift_deg = 0.0;
  bool hue_bias_meaningful = false;
  double mean_chroma_delta = 0.0;
  double mean_value_delta = 0.0;
  std::string bias_summary;
};

// Blind-by-default Colour Study session: target swatches remain private and
// inaccessible via public getters until lock_and_evaluate() is called.
class ColourStudySession {
 public:
  ColourStudySession();

  void load_pack(const ColourStudyPack& pack);
  void load_custom_study(const std::string& title, const std::vector<StudySwatchTarget>& targets);

  const std::string& study_id() const { return study_id_; }
  const std::string& study_title() const { return study_title_; }
  const std::string& study_subtitle() const { return study_subtitle_; }
  const std::string& scene_kind() const { return scene_kind_; }
  bool is_custom_image() const { return is_custom_; }
  bool is_locked() const { return locked_; }
  int round_number() const { return round_number_; }
  int swatch_count() const { return static_cast<int>(user_swatches_.size()); }

  std::vector<std::string> swatch_roles() const;
  const std::vector<RgbColor>& user_swatches() const { return user_swatches_; }
  void set_user_swatch(int index, RgbColor rgb);
  void reset_attempt();

  // Locks the current attempt and computes perceptual ΔE + eye-bias diagnostics.
  const StudyEvaluation& lock_and_evaluate();

  // Strictly std::nullopt before lock_and_evaluate().
  std::optional<std::vector<StudySwatchTarget>> revealed_targets() const;
  std::optional<StudyEvaluation> evaluation() const;

  const std::vector<StudyHistoryEntry>& history() const { return history_; }

 private:
  void init_user_swatches();

  std::string study_id_;
  std::string study_title_;
  std::string study_subtitle_;
  std::string scene_kind_;
  bool is_custom_ = false;
  bool locked_ = false;
  int round_number_ = 1;

  std::vector<StudySwatchTarget> target_swatches_;
  std::vector<RgbColor> user_swatches_;
  std::optional<StudyEvaluation> last_eval_;
  std::vector<StudyHistoryEntry> history_;
};

}  // namespace rp::dashboard::stats
