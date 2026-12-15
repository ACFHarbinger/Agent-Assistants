// Qt-free C++17 core for the native dashboard Review screen (#219). See review_model.hpp.
#include "review_model.hpp"

#include <algorithm>
#include <cctype>
#include <regex>

#include "review_model_detail.hpp"

namespace rp::dashboard::review {

std::vector<double> SyncedClipGroup::play_both_targets() const {
  // syncPlay(): v.currentTime = 0; v.play() for every registered player.
  return std::vector<double>(players_.size(), 0.0);
}

std::vector<double> SyncedClipGroup::step_both_targets(int delta_frames, double fps) const {
  std::vector<double> out;
  out.reserve(players_.size());
  for (const Player& player : players_) {
    out.push_back(next_shared_time(player.time_s, delta_frames, fps, player.duration_s));
  }
  return out;
}

}  // namespace rp::dashboard::review
