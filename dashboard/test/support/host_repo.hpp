#pragma once

// Some Rogue Play tests read the shipped game data (game/data/world_map/world_map.json and
// the plate it names). That data lives in the host Rogue Play repository, not in this one,
// so on a standalone checkout those tests skip (ctest SKIP_RETURN_CODE 77) with a message
// instead of failing. CMake finds the host root (see src/screens/atlas/CMakeLists.txt).
// A test that only needs a file of the host finds it at run time with host_file().

#include <cstdlib>
#include <filesystem>
#include <iostream>

namespace rp::dashboard::test {

inline bool host_has_world_map(const std::filesystem::path& host_root) {
  std::error_code ec;
  return std::filesystem::is_regular_file(host_root / "game" / "data" / "world_map" / "world_map.json",
                                          ec);
}

// `relative` in $ROGUE_PLAY_HOST_ROOT or in the nearest checkout around this file that has it.
// Empty on a standalone checkout.
inline std::filesystem::path host_file(const std::filesystem::path& relative) {
  std::error_code ec;
  if (const char* host = std::getenv("ROGUE_PLAY_HOST_ROOT"); host && *host)
    if (const auto found = host / relative; std::filesystem::exists(found, ec)) return found;
  for (auto dir = std::filesystem::path(__FILE__).parent_path(); dir != dir.root_path(); dir = dir.parent_path())
    if (std::filesystem::exists(dir / relative, ec)) return dir / relative;
  return {};
}

inline int skip_without_host_data(const std::filesystem::path& host_root) {
  std::cout << "SKIPPED: the host Rogue Play repository's game/data/world_map is not at "
            << host_root.string()
            << " (set -DRP_ATLAS_REPO_ROOT=<checkout> or ROGUE_PLAY_HOST_ROOT at configure time)\n";
  return 77;
}

}  // namespace rp::dashboard::test
