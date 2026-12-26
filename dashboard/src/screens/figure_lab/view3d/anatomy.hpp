#pragma once

#include <array>
#include <optional>
#include <string>

#include "screens/figure_lab/view3d/figure_measure.hpp"

namespace rp::dashboard::figure_lab {

// Two compressed variants exceed four million faces after decoding.
inline constexpr int kStudyTriangleLimit = 6000000;

// The file remains in figure space. Only the ruler changes. Station heights
// and exclusion distances are in mm, even for unit-height source meshes.
enum class Station { Crown, Eyes, Chin, Shoulder, Bust, Underbust, Waist, Hips,
                     Inseam, Knee, Ankle, Floor, Count };
inline constexpr int kStations = static_cast<int>(Station::Count);
const char* station_name(Station s);
bool has_section(Station s);

struct AnatomyMarks {
  int headwear = 0;
  int heel = 0;
  bool confirmed = false;  // user checked both ends of the envelope
  bool file_metres = false;  // explicit override for files of known scale
  std::array<std::optional<int>, kStations> height{};
};

struct Section {
  double width = 0, depth = 0, circumference = 0;
  bool isolated = false;
};

// Only a closed, unambiguous central loop yields dimensions.
std::optional<Section> central_contour(const FigureSlice& slice, double units_to_mm,
                                       std::string& note);

struct StationReading {
  std::optional<double> mm;
  std::optional<Section> section;
  bool placed = false;
  std::string note;
};

struct Anatomy {
  ScaleBasis basis = ScaleBasis::None;
  double mm_per_unit = 0;
  double stature = 0;  // working bounds for projection, including provisional fits
  std::string warning;
  std::array<StationReading, kStations> readings{};
  const StationReading& at(Station s) const { return readings[static_cast<int>(s)]; }
};

Anatomy measure_anatomy(const FigureMesh& mesh, const CardTargets& targets,
                        const AnatomyMarks& marks);

enum class Dimension { Height, Width, Depth, Circumference };
std::optional<double> dimension(const StationReading& row, Dimension kind);
// Subtract at full precision before rounding for display.
std::optional<int> difference_mm(const StationReading& row, const StationReading& reference,
                                  Dimension kind);

}  // namespace rp::dashboard::figure_lab
