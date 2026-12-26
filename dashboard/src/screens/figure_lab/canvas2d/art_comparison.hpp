#pragma once

#include <array>
#include <optional>

#include "screens/figure_lab/canvas2d/canvas2d_model.hpp"

namespace rp::dashboard::figure_lab {

// The default rows are drawing aids. Only a placed chin can establish a head unit.
enum class Guide { Eyes, Chin, Knees };
inline constexpr std::array<Guide, 3> kGuides{Guide::Eyes, Guide::Chin, Guide::Knees};
const char* guide_name(Guide guide);

struct ArtGuides {
  std::array<std::optional<double>, 3> marks{};
  double row(Guide guide, const ImageFrame& frame) const;
  bool place(Guide guide, double y, const ImageFrame& frame);
  std::optional<double> headUnits(const CanvasLandmarks& lm) const;
};

struct HeightComparison {
  double target_cm;
  double preview_cm;
  double difference_cm;
  double allowance_cm;
  bool within;
};

// With a card-calibrated image the original matches by construction. The comparison
// describes the proposed change on the original ruler, never an independent stature.
std::optional<HeightComparison> compare_height(const CanvasLandmarks& lm, const CardTargets& card,
                                               double height_factor, double tolerance);

struct ArtPlacement {
  double scale;
  double left;
  double top;
};
std::optional<ArtPlacement> align_frame(const ImageFrame& source, const ImageFrame& target);
std::optional<ArtPlacement> lineup_placement(const ImageFrame& source, double height_cm,
                                             double pixels_per_cm, double centre, double floor);
}  // namespace rp::dashboard::figure_lab
