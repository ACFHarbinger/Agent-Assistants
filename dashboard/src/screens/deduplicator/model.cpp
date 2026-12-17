#include "model.hpp"

#include <algorithm>
#include <filesystem>
#include <regex>

namespace rp::dashboard::deduplicator {
namespace {
using json_lite::Value;

std::optional<Photo> photo(const Value* value, std::set<std::string>& seen) {
  if (!value || !value->is_object()) return {};
  Photo p{value->string_or("path"), value->string_or("sha256"), value->string_or("reason"),
          value->int_or("width"), value->int_or("height"), value->bool_or("edited")};
  if (p.path.find('\0') != std::string::npos || !std::filesystem::path(p.path).is_absolute() ||
      !seen.insert(p.path).second || p.width < 1 || p.height < 1 || p.reason.empty() ||
      !value->find("edited") || !value->find("edited")->is_bool() || p.hash.size() != 64 ||
      p.hash.find_first_not_of("0123456789abcdef") != std::string::npos)
    return {};
  return p;
}

// Match the visible provenance naming conventions. Card and sheet locks are
// authoritative on the host and are rechecked there at move time.
bool named_master(const std::string& path) {
  static const std::regex marker("(^|[-_.])locked([-_.]|$)", std::regex::icase);
  const std::filesystem::path file(path);
  if (std::regex_search(file.stem().string(), marker)) return true;
  static const std::regex folder("locked", std::regex::icase);
  for (const auto& part : file.parent_path())
    if (std::regex_match(part.string(), folder)) return true;
  return false;
}
}  // namespace

std::optional<Review> Review::parse(std::string_view text) {
  Value root;
  if (!json_lite::parse(text, root)) return {};
  const auto* groups = root.find("groups");
  const auto* moved = root.find("moved");
  if (!groups || !groups->is_array() || !moved || !moved->is_array()) return {};
  Review out;
  out.summary_ = root.string_or("summary");
  if (out.summary_.empty()) return {};
  out.moved_ = moved->arr_val.size();
  std::set<std::string> seen;
  std::size_t index = 0;
  for (const auto& group : groups->arr_val) {
    ++index;
    auto keep = photo(group.find("keep"), seen);
    auto* copies = group.find("duplicates");
    if (!keep || !copies || !copies->is_array() || copies->arr_val.empty()) return {};
    for (const auto& item : copies->arr_val) {
      auto copy = photo(&item, seen);
      if (!copy) return {};
      out.pairs_.push_back({index, *keep, *copy, named_master(copy->path)});
    }
  }
  out.groups_ = *groups;
  return out;
}

bool Review::choose(std::size_t index, bool enabled) {
  if (moved_ || index >= pairs_.size() || pairs_[index].locked) return false;
  if (enabled) selection_.insert(index);
  else selection_.erase(index);
  return true;
}

std::vector<std::string> Review::paths() const {
  std::vector<std::string> selected;
  for (auto index : selection_) selected.push_back(pairs_[index].copy.path);
  return selected;
}

std::string Review::payload() const {
  if (selection_.empty()) return {};
  auto selected = Value::array();
  for (const auto& path : paths()) selected.arr_val.push_back(Value::string(path));
  return json_lite::dump(Value::object({{"groups", groups_}, {"selected", selected}}));
}

std::string process_error(std::string_view detail, bool moving) {
  if (moving && (detail.find("Review differs from current scan") != detail.npos ||
                 detail.find("Image changed:") != detail.npos || detail.find("Path changed:") != detail.npos))
    return "Files changed since review. Check _dupes and scan again.\n" + std::string(detail);
  return std::string(moving ? "Move failed. Check _dupes before rescanning.\n" : "Scan failed.\n") +
         std::string(detail);
}

}  // namespace rp::dashboard::deduplicator
