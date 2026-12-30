#include "model.hpp"

#include <algorithm>
#include <filesystem>
#include <regex>

namespace rp::dashboard::deduplicator {
namespace {
using json_lite::Value;

bool valid_hash(const std::string& hash) {
  return hash.size() == 64 && hash.find_first_not_of("0123456789abcdef") == std::string::npos;
}

bool valid_path(const std::string& path) {
  return path.find('\0') == std::string::npos && std::filesystem::path(path).is_absolute();
}

std::optional<Photo> photo(const Value* value, std::set<std::string>& seen) {
  if (!value || !value->is_object()) return {};
  Photo p{value->string_or("path"), value->string_or("sha256"), value->string_or("reason"),
          value->int_or("width"), value->int_or("height"), value->bool_or("edited")};
  if (!valid_path(p.path) || !seen.insert(p.path).second || p.width < 1 || p.height < 1 ||
      p.reason.empty() || !value->find("edited") || !value->find("edited")->is_bool() ||
      !valid_hash(p.hash))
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

bool locked_photo(const Value* value, const std::string& path) {
  if (named_master(path)) return true;
  if (!value) return false;
  if (value->bool_or("locked") || value->bool_or("master")) return true;
  const auto reason = value->string_or("reason");
  return reason.find("locked master") != std::string::npos;
}

std::optional<Hint> hint_from_value(const Value& value) {
  if (!value.is_object()) return {};
  Hint hint;
  hint.a = value.string_or("a");
  hint.b = value.string_or("b");
  if (hint.a.empty()) hint.a = value.string_or("path_a");
  if (hint.b.empty()) hint.b = value.string_or("path_b");
  if (!valid_path(hint.a) || !valid_path(hint.b) || hint.a == hint.b) return {};
  hint.sha256_a = value.string_or("sha256_a");
  hint.sha256_b = value.string_or("sha256_b");
  if (!hint.sha256_a.empty() && !valid_hash(hint.sha256_a)) return {};
  if (!hint.sha256_b.empty() && !valid_hash(hint.sha256_b)) return {};
  if (!hint.sha256_a.empty() && hint.sha256_a == hint.sha256_b) return {};
  hint.dhash_bits = value.opt_int("dhash_bits");
  hint.phash_bits = value.opt_int("phash_bits");
  hint.color_distance = value.opt_int("color_distance");
  hint.note = value.string_or("note", "possible copy, not merged");
  return hint;
}

Hint hint_from_pair(const Photo& keep, const Photo& copy) {
  Hint hint;
  if (keep.path <= copy.path) {
    hint.a = keep.path;
    hint.b = copy.path;
    hint.sha256_a = keep.hash;
    hint.sha256_b = copy.hash;
  } else {
    hint.a = copy.path;
    hint.b = keep.path;
    hint.sha256_a = copy.hash;
    hint.sha256_b = keep.hash;
  }
  hint.note = copy.reason.empty() ? "possible copy, not merged" : copy.reason;
  return hint;
}

bool hint_has_distance(const Hint& hint) {
  return hint.dhash_bits || hint.phash_bits || hint.color_distance;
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
  std::vector<Hint> derived;
  std::size_t index = 0;
  for (const auto& group : groups->arr_val) {
    ++index;
    auto keep = photo(group.find("keep"), seen);
    auto* copies = group.find("duplicates");
    if (!keep || !copies || !copies->is_array() || copies->arr_val.empty()) return {};
    for (const auto& item : copies->arr_val) {
      auto copy = photo(&item, seen);
      if (!copy) return {};
      const bool locked = locked_photo(&item, copy->path);
      if (copy->hash != keep->hash) {
        derived.push_back(hint_from_pair(*keep, *copy));
        continue;
      }
      if (locked) continue;
      out.pairs_.push_back({index, *keep, *copy, false});
    }
  }
  const auto* hints = root.find("hints");
  if (hints && hints->is_array()) {
    for (const auto& item : hints->arr_val) {
      auto hint = hint_from_value(item);
      if (!hint) return {};
      out.hints_.push_back(*hint);
    }
  } else {
    out.hints_ = std::move(derived);
  }
  out.distances_missing_ = std::any_of(out.hints_.begin(), out.hints_.end(),
                                       [](const Hint& hint) { return !hint_has_distance(hint); });
  out.groups_ = *groups;
  return out;
}

bool Review::choose(std::size_t index, bool enabled) {
  if (moved_ || index >= pairs_.size() || pairs_[index].locked) return false;
  if (pairs_[index].copy.hash != pairs_[index].keep.hash) return false;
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
