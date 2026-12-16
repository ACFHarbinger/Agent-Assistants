// Internal helpers shared by the atlas_building_model*.cpp files.
#pragma once

#include <cctype>
#include <string>
#include <string_view>

namespace rp::dashboard::atlas_buildings::detail_building_model {

constexpr double kPi = 3.14159265358979323846;
constexpr double kDegToRad = kPi / 180.0;

inline std::string to_lower(std::string_view sv) {
  std::string out(sv);
  for (char& ch : out) {
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  return out;
}

}  // namespace rp::dashboard::atlas_buildings::detail_building_model
