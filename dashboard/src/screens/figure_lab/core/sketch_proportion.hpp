#pragma once
// Figure Lab core (HITL-DASH): manual Sketch Proportion Check model. Qt-free.
//
// Human-first contract:
//   - The user opens their own sketch and manually places anatomical landmarks (crown, chin,
//     L/R shoulders, bust, waist, hip, crotch, knee, heel) and optional band width spans.
//   - Zero auto-detection, zero auto-correction, zero image warping.
//   - Computes measured height/width ratios (% of crown-to-heel height) and compares them
//     against the selected character card's target ratios with signed %H deltas.

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "screens/figure_lab/core/figure_profile.hpp"

namespace rp::dashboard::figure_lab {

enum class SketchLandmark {
  Crown = 0,
  Chin,
  LeftShoulder,
  RightShoulder,
  Bust,
  Waist,
  Hip,
  Crotch,
  Knee,
  Heel,
};

inline constexpr std::size_t kSketchLandmarkCount = 10;
inline constexpr std::array<SketchLandmark, kSketchLandmarkCount> kSketchLandmarks{
    SketchLandmark::Crown,        SketchLandmark::Chin,
    SketchLandmark::LeftShoulder, SketchLandmark::RightShoulder,
    SketchLandmark::Bust,         SketchLandmark::Waist,
    SketchLandmark::Hip,          SketchLandmark::Crotch,
    SketchLandmark::Knee,         SketchLandmark::Heel,
};

const char* sketch_landmark_id(SketchLandmark lm);
const char* sketch_landmark_label(SketchLandmark lm);
bool sketch_landmark_supports_span(SketchLandmark lm);

struct SketchMark {
  double x = 0.0;
  double y = 0.0;
  bool placed = false;
  std::optional<double> span_left_x;
  std::optional<double> span_right_x;

  bool has_span() const;
  double span_width_px() const;
};

struct CardProportionTargets {
  std::optional<double> head_heights;
  std::string head_source;

  std::optional<double> head_height_pct;
  std::optional<double> chin_pct;
  std::optional<double> shoulder_pct;
  double bust_pct = 72.0;   // Figure Lab canonical bust station
  double waist_pct = 62.0;  // Figure Lab canonical waist station
  double hip_pct = 52.0;    // Figure Lab canonical hip station
  std::optional<double> crotch_pct;
  std::optional<double> knee_pct;

  std::optional<double> shoulder_width_pct;
  std::optional<double> bust_width_pct;
  std::optional<double> waist_width_pct;
  std::optional<double> hip_width_pct;

  std::optional<double> waist_to_hip_ratio;
  std::optional<double> shoulder_to_hip_ratio;
  std::optional<double> leg_to_torso_ratio;

  std::string build_source;
  std::string bust_source;
};

CardProportionTargets card_proportion_targets(
    const CardTargets& card, std::optional<double> card_head_heights = std::nullopt);

struct ProportionDeltaRow {
  std::string key;
  std::string label;
  std::string kind;  // "height", "width", "ratio"
  std::string unit;  // "%H" or "x"
  std::optional<double> measured;
  std::optional<double> measured_cm;
  std::optional<double> target;
  std::optional<double> delta;  // measured - target (signed %H for height/width, signed ratio for "x")
  std::string target_note;
  std::string status_note;
};

struct SketchProportionReport {
  bool has_stature = false;
  double stature_px = 0.0;
  std::optional<double> cm_per_px;
  std::optional<double> measured_head_units;
  std::optional<double> target_head_units;
  std::optional<double> head_units_delta;
  std::optional<double> shoulder_tilt_deg;
  int placed_count = 0;
  std::vector<ProportionDeltaRow> rows;
  std::string summary;
};

std::string format_signed_pct_h(double delta);
std::string format_signed_ratio(double delta);

class SketchProportionModel {
 public:
  void place_landmark(SketchLandmark lm, double x, double y);
  void place_band_with_span(SketchLandmark lm, double center_x, double y, double left_x,
                            double right_x);
  void set_band_span(SketchLandmark lm, double left_x, double right_x);
  void clear_landmark(SketchLandmark lm);
  void clear_all();

  bool can_undo() const { return !undo_stack_.empty(); }
  bool undo();

  const SketchMark& mark(SketchLandmark lm) const;
  const std::array<SketchMark, kSketchLandmarkCount>& marks() const { return marks_; }
  int placed_count() const;
  std::optional<SketchLandmark> next_unplaced() const;

  SketchProportionReport evaluate(
      const CardTargets& card, std::optional<double> card_head_heights = std::nullopt) const;

 private:
  void push_undo();

  std::array<SketchMark, kSketchLandmarkCount> marks_{};
  std::vector<std::array<SketchMark, kSketchLandmarkCount>> undo_stack_;
};

}  // namespace rp::dashboard::figure_lab
