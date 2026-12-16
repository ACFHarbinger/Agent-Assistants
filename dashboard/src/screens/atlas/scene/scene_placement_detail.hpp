// Internal helpers shared by the scene_placement*.cpp files.
#pragma once

#include <algorithm>
#include <cmath>
#include <limits>

#include "scene_placement.hpp"

namespace rp::dashboard::atlas_scene::detail_placement {

constexpr double kPi = 3.141592653589793;
constexpr double kInf = std::numeric_limits<double>::infinity();

// Euclidean distance from (x, z) to a box (0 inside).
inline double point_box_distance(double x, double z, const Aabb2& b) {
  const double dx = std::max({b.min_x - x, 0.0, x - b.max_x});
  const double dz = std::max({b.min_z - z, 0.0, z - b.max_z});
  return std::hypot(dx, dz);
}

}  // namespace rp::dashboard::atlas_scene::detail_placement
