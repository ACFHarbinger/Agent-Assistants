#include "screens/figure_lab/canvas2d/art_comparison.hpp"

#include <cmath>

namespace rp::dashboard::figure_lab {

const char* guide_name(Guide guide) {
  constexpr const char* names[]{"Eyes", "Chin", "Knees"};
  return names[static_cast<int>(guide)];
}

double ArtGuides::row(Guide guide, const ImageFrame& frame) const {
  constexpr double defaults[]{0.935, 0.87, 0.27};
  const auto i = static_cast<int>(guide);
  return marks[i].value_or(band_row(frame, defaults[i]));
}

bool ArtGuides::place(Guide guide, double y, const ImageFrame& frame) {
  if (!(frame.crown_y < y && y < frame.floor_y)) return false;
  const auto i = static_cast<int>(guide);
  for (int j = 0; j < static_cast<int>(marks.size()); ++j) {
    if (marks[j] && ((j < i && y <= *marks[j]) || (j > i && y >= *marks[j]))) return false;
  }
  marks[i] = y;
  return true;
}

std::optional<double> ArtGuides::headUnits(const CanvasLandmarks& lm) const {
  const auto chin = marks[static_cast<int>(Guide::Chin)];
  const auto& f = lm.frame;
  if (!lm.is_placed(kPlacedCrown) || !lm.is_placed(kPlacedFloor) || !chin ||
      !(f.crown_y < *chin && *chin < f.floor_y)) return {};
  return (f.floor_y - f.crown_y) / (*chin - f.crown_y);
}

std::optional<HeightComparison> compare_height(const CanvasLandmarks& lm, const CardTargets& card,
                                               double height_factor, double tolerance) {
  const auto scale = ruler_scale(lm, card);
  if (!scale.cm_per_px || !std::isfinite(*scale.cm_per_px) ||
      !std::isfinite(height_factor) || height_factor <= 0 ||
      !std::isfinite(tolerance) || tolerance < 0) return {};
  const double target = *card.height_cm;
  const double preview = (lm.frame.floor_y - lm.frame.crown_y) * *scale.cm_per_px * height_factor;
  const double delta = preview - target;
  return HeightComparison{target, preview, delta, target * tolerance,
                          std::abs(delta) <= target * tolerance + 1e-8};
}

std::optional<ArtPlacement> align_frame(const ImageFrame& source, const ImageFrame& target) {
  const auto valid = [](const ImageFrame& f) {
    return f.floor_y > f.crown_y && std::isfinite(f.floor_y) && std::isfinite(f.crown_y) &&
           std::isfinite(f.centre_x);
  };
  if (!valid(source) || !valid(target)) return {};
  const double scale = (target.floor_y - target.crown_y) / (source.floor_y - source.crown_y);
  return ArtPlacement{scale, target.centre_x - scale * source.centre_x,
                      target.floor_y - scale * source.floor_y};
}

std::optional<ArtPlacement> lineup_placement(const ImageFrame& source, double height_cm,
                                             double pixels_per_cm, double centre, double floor) {
  if (!(height_cm > 0 && pixels_per_cm > 0)) return {};
  return align_frame(source, {centre, floor, floor - height_cm * pixels_per_cm});
}
}  // namespace rp::dashboard::figure_lab
