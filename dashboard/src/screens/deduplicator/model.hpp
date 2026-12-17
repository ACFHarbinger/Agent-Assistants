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

// Only references to copies in this exact report can become selections. Keep
// the full CLI groups for the engine's mandatory rescan, including unknown fields.
class Review {
 public:
  static std::optional<Review> parse(std::string_view text);
  const std::string& summary() const { return summary_; }
  const std::vector<Pair>& pairs() const { return pairs_; }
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
  std::set<std::size_t> selection_;
};

std::string process_error(std::string_view detail, bool moving);

}  // namespace rp::dashboard::deduplicator
