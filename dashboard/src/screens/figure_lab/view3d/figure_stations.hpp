#pragma once
// Figure Lab M2 A04: stations taken from the mesh, not from a default adult.
//
// Bust is the largest depth in a chest band, waist the smallest width, hips the largest
// width below the waist. Facing comes from the shoulder and hip slice axes. A truncated
// mesh is reported as unreliable. Qt-free.

#include <array>
#include <optional>
#include <string>

#include "screens/figure_lab/core/figure_profile.hpp"
#include "screens/figure_lab/view3d/figure_mesh.hpp"
#include "screens/figure_lab/view3d/figure_slice.hpp"

namespace rp::dashboard::figure_lab {

struct MeshStations {
  std::array<double, 3> band_at{0.72, 0.62, 0.52};  // bust, waist, hips
  std::array<bool, 3> found{false, false, false};
  std::string source = "proxy";  // "derived" when the mesh yielded a station
};

MeshStations derive_stations(const FigureMesh& figure);

// Shoulder (70-78 %) and hip (48-56 %) slice axes. 0 = faces front or back.
std::optional<double> figure_facing_shoulders_hips(const FigureMesh& figure,
                                                   double reference_height = 0);

// Body perimeter of a cut, from chained segments of the body part. 0 when empty.
double slice_perimeter(const FigureSlice& slice);

// Crown to the narrowest neck cut between 80 % and 92 % of height. nullopt when no neck is found.
std::optional<double> measure_head_height(const FigureMesh& figure);

}  // namespace rp::dashboard::figure_lab
