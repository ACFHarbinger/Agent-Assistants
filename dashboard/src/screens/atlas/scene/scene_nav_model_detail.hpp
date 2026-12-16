// Internal helper shared by the scene_nav_model*.cpp files.
#pragma once

#include <algorithm>

namespace rp::dashboard::atlas_scene::detail_nav {

inline double clamp_d(double v, double lo, double hi) {
  return std::max(lo, std::min(hi, v));
}

}  // namespace rp::dashboard::atlas_scene::detail_nav
