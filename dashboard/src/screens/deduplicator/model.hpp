#pragma once

#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "core/json/json_lite.hpp"

namespace rp::dashboard::deduplicator {

struct Photo {
  std::string path, hash, reason;
  int64_t width, height;
  bool edited;
};

struct Pair {
  std::size_t group;
  Photo keep, copy;
  bool locked;
};

// Near matches are hints. Distances are optional because the current crawl
// report on main still lists near copies inside groups without distances.
struct Hint {
  std::string a, b, sha256_a, sha256_b, note;
  std::optional<int64_t> dhash_bits, phash_bits, color_distance;
};

// Only references to copies in this exact report can become selections. Keep
// the full CLI groups for the engine's mandatory rescan, including unknown fields.
class Review {
 public:
  static std::optional<Review> parse(std::string_view text);
  const std::string& summary() const { return summary_; }
  const std::vector<Pair>& pairs() const { return pairs_; }
  const std::vector<Hint>& hints() const { return hints_; }
  bool distances_missing() const { return distances_missing_; }
  bool choose(std::size_t index, bool enabled);
  bool selected(std::size_t index) const { return selection_.count(index); }
  std::size_t count() const { return selection_.size(); }
  std::vector<std::string> paths() const;
  std::string payload() const;
  std::size_t moved() const { return moved_; }

 private:
  std::string summary_;
  std::size_t moved_ = 0;
  json_lite::Value groups_;
  std::vector<Pair> pairs_;
  std::vector<Hint> hints_;
  std::set<std::size_t> selection_;
  bool distances_missing_ = false;
};

std::string process_error(std::string_view detail, bool moving);

}  // namespace rp::dashboard::deduplicator
