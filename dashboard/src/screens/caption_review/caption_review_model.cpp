#include "caption_review_model.hpp"

#include "core/json/json.hpp"

#include <algorithm>
#include <set>
#include <tuple>

namespace rp::dashboard::caption_review {
namespace {
using json::JsonValue;

bool decision(const JsonValue& row, std::optional<bool>& dest) {
  if (!row.has("approved")) return false;
  const auto& value = row.at("approved");
  if (value.is_bool()) dest = value.boolean;
  return value.is_bool() || value.is_null();
}

JsonValue decision(std::optional<bool> state) {
  return state ? JsonValue::make_bool(*state) : JsonValue{};
}
}  // namespace

std::string Group::effective(const std::string& file) const {
  auto entry = overrides.find(file);
  return entry == overrides.end() ? caption : entry->second;
}

bool operator==(const Group& a, const Group& b) {
  return std::tie(a.files, a.caption, a.approved, a.warning, a.overrides) ==
         std::tie(b.files, b.caption, b.approved, b.warning, b.overrides);
}

bool operator==(const Review& a, const Review& b) {
  return std::tie(a.bundle, a.revision, a.brief, a.approved, a.groups) ==
         std::tie(b.bundle, b.revision, b.brief, b.approved, b.groups);
}

bool matches(const Group& group, Filter filter) {
  switch (filter) {
    case Filter::All: return true;
    case Filter::Pending: return !group.approved.has_value();
    case Filter::Approved: return group.approved == true;
    case Filter::Revision: return group.approved == false;
    case Filter::Flagged: return group.warning;
  }
  return false;
}

Progress progress(const Review& review) {
  Progress result;
  for (const auto& group : review.groups) {
    ++result.total;
    if (matches(group, Filter::Approved)) ++result.approved;
    if (group.warning) ++result.flagged;
  }
  return result;
}

bool parse_review(const std::string& body, Review& out) {
  JsonValue root;
  Review next;
  if (!json::json_parse(body, root) || !root.at("brief").is_string() ||
      !root.at("groups").is_array() || !decision(root, next.approved)) return false;
  next.bundle = root.at("bundle").as_string();
  next.revision = root.at("revision").as_string();
  next.brief = root.at("brief").str;
  if (next.bundle.empty() || next.revision.empty()) return false;
  std::set<std::string> seen;
  for (const auto& row : root.at("groups").array) {
    Group group;
    if (!row.at("caption").is_string() || !row.at("warning").is_bool() ||
        !row.at("files").is_array() || row.at("files").array.empty() ||
        !decision(row, group.approved)) return false;
    group.caption = row.at("caption").str;
    group.warning = row.at("warning").boolean;
    for (const auto& name : row.at("files").array) {
      if (!name.is_string() || name.str.empty() || !seen.insert(name.str).second) return false;
      group.files.push_back(name.str);
    }
    const auto& overrides = row.at("overrides");
    if (row.has("overrides") && !overrides.is_object()) return false;
    for (const auto& [file, text] : overrides.object) {
      if (!text.is_string() ||
          std::find(group.files.begin(), group.files.end(), file) == group.files.end()) return false;
      group.overrides.emplace(file, text.str);
    }
    next.groups.push_back(std::move(group));
  }
  if (next.groups.empty()) return false;
  out = std::move(next);
  return true;
}

std::string save_body(const Review& review) {
  // Hashes and the audit are server-owned. Send membership for the revision check.
  auto root = JsonValue::make_object();
  root.object["bundle"] = JsonValue::make_string(review.bundle);
  root.object["revision"] = JsonValue::make_string(review.revision);
  root.object["brief"] = JsonValue::make_string(review.brief);
  root.object["approved"] = decision(review.approved);
  auto rows = JsonValue::make_array();
  for (const auto& group : review.groups) {
    auto row = JsonValue::make_object();
    row.object["caption"] = JsonValue::make_string(group.caption);
    row.object["approved"] = decision(group.approved);
    row.object["warning"] = JsonValue::make_bool(group.warning);
    auto files = JsonValue::make_array();
    for (const auto& file : group.files) files.array.push_back(JsonValue::make_string(file));
    row.object["files"] = std::move(files);
    if (!group.overrides.empty()) {
      auto edits = JsonValue::make_object();
      for (const auto& [file, caption] : group.overrides)
        edits.object[file] = JsonValue::make_string(caption);
      row.object["overrides"] = std::move(edits);
    }
    rows.array.push_back(std::move(row));
  }
  root.object["groups"] = std::move(rows);
  return json::json_stringify(root);
}
}  // namespace rp::dashboard::caption_review
