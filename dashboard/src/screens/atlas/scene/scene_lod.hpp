#pragma once

// Qt-free: the one building LOD rule the game and the street scene share (#278, M-3D-13).
//
// Its numbers are in the host repository's game/data/render/building_lod.json, which the game
// reads in game/scripts/render/building_lod.gd. Both sides must give the levels in
// game/test/fixtures/building_lod_traces.json (atlas_scene_core_tests replays it). Choosing
// other numbers is a change in the host repository; this code follows the file.
//
// For one building, with the distance from the eye to the centre of its box above ground and
// the radius of that box (ModelFit):
//   1. rule level: LOD1 from max(lod1_m, radius * lod1_radius_mul), LOD2 from max(lod2_m,
//      radius * lod2_radius_mul, the LOD1 distance). A level gets coarser at its distance and
//      finer again only return_band_m inside it, so it depends on the building's last level;
//   2. zoom floor: Street never draws LOD0, District and coarser draw LOD2;
//   3. missing files: the next finer level on disk, else the next coarser one.
// Only the rule level is kept. Keeping the result of 2 or 3 would feed the zoom tier back into
// the rule, and the level would depend on how often it was asked for.

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

#include "screens/atlas/buildings/atlas_building_mesh.hpp"
#include "screens/atlas/scene/scene_placement.hpp"

namespace rp::dashboard::atlas_scene {

// The values here are the built-in copy, used when there is no rule file to read.
struct BuildingLodRule {
  atlas_buildings::LodDistances distances{40.0, 100.0, 4.5, 8.0};
  double return_band_m = 5.0;
  // How far a coarser level may stick out of LOD0's bounds on any side and still count: the
  // larger of the two, the second as a fraction of LOD0's extent (lod_bounds_line_up).
  double align_tolerance_m = 1.5;
  double align_tolerance_frac = 0.10;
  double max_buried_frac = kMaxBuriedFrac;  // model_ground_y
};

struct BuildingLodRuleFile {
  BuildingLodRule rule;        // the file's numbers, or all built-in ones: never a mix
  std::filesystem::path file;  // where it was looked for (empty without a host root)
  bool from_file = false;
  // Set when the file is there but cannot be used: unreadable, not JSON, another schema, or a
  // value that is not a finite number of 0 or more. Show it; a missing file leaves it empty.
  std::string error;
};

// Reads `<host_root>/game/data/render/building_lod.json`. The checks on the schema and the values
// are the game's, but the JSON must be strict: a trailing comma or a byte order mark, which the
// game's reader lets through, is an error here.
BuildingLodRuleFile load_building_lod_rule(const std::filesystem::path& host_root);

// Step 1 above: 0, 1 or 2. `current` is what this returned last time for the same building, or
// -1 the first time, when there is no return band.
int building_lod_level(const BuildingLodRule& rule, int current, double distance_m, double radius_m);

// The last rule level of every building in the scene.
class BuildingLodLevels {
 public:
  // Forgets every level, for a scene of `buildings` buildings.
  void reset(std::size_t buildings) { levels_.assign(buildings, -1); }
  // The level to draw for one building (steps 1 to 3), -1 when it has no files (draw the box).
  // Asking again from the same place gives the same answer. `building` < the count at reset.
  int choose(const BuildingLodRule& rule, std::size_t building, double distance_m, double radius_m,
             int tier_floor, const atlas_buildings::LodSet& lods);
  // The kept rule level, before the floor and the missing-file fallback; -1 when never asked.
  int rule_level(std::size_t building) const { return levels_.at(building); }

 private:
  std::vector<int> levels_;
};

}  // namespace rp::dashboard::atlas_scene
