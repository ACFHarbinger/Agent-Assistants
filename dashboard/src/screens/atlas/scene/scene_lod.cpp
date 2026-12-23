#include "screens/atlas/scene/scene_lod.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <system_error>
#include <utility>

#include "screens/atlas/common/atlas_json.hpp"

namespace rp::dashboard::atlas_scene {

namespace ab = rp::dashboard::atlas_buildings;

namespace {

constexpr const char* kSchema = "building-lod@1";

// Fills `rule` from the file's text. Returns what is wrong with it, or "" when all is well.
std::string parse_rule(const std::string& text, BuildingLodRule& rule) {
  atlas_json::JsonValue root;
  std::string err;
  if (!atlas_json::parse_json(text, root, &err)) return "not valid JSON (" + err + ")";
  if (!root.is_object()) return "not a JSON object";
  if (root.str_or("schema") != kSchema) return std::string("schema is not ") + kSchema;
  const std::pair<const char*, double*> fields[] = {
      {"lod1_min_m", &rule.distances.lod1_m},
      {"lod2_min_m", &rule.distances.lod2_m},
      {"lod1_radius_mul", &rule.distances.lod1_radius_mul},
      {"lod2_radius_mul", &rule.distances.lod2_radius_mul},
      {"return_band_m", &rule.return_band_m},
      {"align_tolerance_m", &rule.align_tolerance_m},
      {"align_tolerance_frac", &rule.align_tolerance_frac},
      {"max_buried_frac", &rule.max_buried_frac},
  };
  for (const auto& [key, value] : fields) {
    const double v = root.dbl_or(key, -1.0);
    if (!std::isfinite(v) || v < 0.0) return std::string(key) + " must be a number, 0 or more";
    *value = v;
  }
  return {};
}

}  // namespace

BuildingLodRuleFile load_building_lod_rule(const std::filesystem::path& host_root) {
  BuildingLodRuleFile out;
  if (host_root.empty()) return out;
  out.file = host_root / "game" / "data" / "render" / "building_lod.json";
  // The entry itself, so a dangling link or a folder without access is an error, not "missing".
  std::error_code ec;
  if (std::filesystem::symlink_status(out.file, ec).type() == std::filesystem::file_type::not_found) {
    return out;
  }
  std::ifstream in;
  if (std::filesystem::is_regular_file(out.file, ec)) in.open(out.file, std::ios::binary);
  std::ostringstream text;
  if (in.is_open()) text << in.rdbuf();
  if (!in.is_open() || in.bad()) {
    out.error = "cannot be read";
    return out;
  }
  BuildingLodRule read;
  out.error = parse_rule(text.str(), read);
  if (out.error.empty()) {
    out.rule = read;
    out.from_file = true;
  }
  return out;
}

int building_lod_level(const BuildingLodRule& rule, int current, double distance_m,
                       double radius_m) {
  const double distance = std::isfinite(distance_m) ? std::max(distance_m, 0.0) : 0.0;
  const int outward = ab::desired_lod_for_distance(distance, radius_m, rule.distances);
  if (current < 0) return outward;
  const auto starts = ab::lod_start_distances(radius_m, rule.distances);
  int level = std::max(outward, std::min(current, 2));
  while (level > 0 && distance < starts[static_cast<std::size_t>(level - 1)] - rule.return_band_m) {
    --level;
  }
  return level;
}

int BuildingLodLevels::choose(const BuildingLodRule& rule, std::size_t building, double distance_m,
                              double radius_m, int tier_floor, const ab::LodSet& lods) {
  int& level = levels_.at(building);
  level = building_lod_level(rule, level, distance_m, radius_m);
  return ab::choose_available_lod(std::max(level, std::clamp(tier_floor, 0, 2)), lods);
}

}  // namespace rp::dashboard::atlas_scene
