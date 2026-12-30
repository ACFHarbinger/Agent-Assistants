#include "caption_review_model.hpp"

#include "core/json/json.hpp"

#include <algorithm>
#include <cctype>
#include <string>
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

namespace {
bool contraction_at(const std::string& text, std::size_t i, std::size_t& n) {
  static constexpr const char* kForms[] = {"'s", "'t", "'re", "'ve", "'m", "'ll", "'d"};
  for (const char* form : kForms) {
    const std::size_t len = std::char_traits<char>::length(form);
    if (i + len <= text.size() && text.compare(i, len, form) == 0) {
      n = len;
      return true;
    }
  }
  return false;
}

bool letter(unsigned char c) { return std::isalpha(c) != 0; }
bool digit(unsigned char c) { return std::isdigit(c) != 0; }
bool space(unsigned char c) { return std::isspace(c) != 0; }
}  // namespace

int clip_token_count(const std::string& text) {
  // Documented offline fallback: CLIP pre-tokens, matching caption_tokens.py
  // when a local BPE vocab is not loaded in this process.
  std::string clean;
  clean.reserve(text.size());
  bool pending_space = false;
  for (unsigned char c : text) {
    if (space(c)) {
      pending_space = !clean.empty();
      continue;
    }
    if (pending_space) {
      clean.push_back(' ');
      pending_space = false;
    }
    clean.push_back(static_cast<char>(std::tolower(c)));
  }
  int tokens = 0;
  for (std::size_t i = 0; i < clean.size();) {
    std::size_t n = 0;
    if (contraction_at(clean, i, n)) {
      ++tokens;
      i += n;
      continue;
    }
    const unsigned char c = static_cast<unsigned char>(clean[i]);
    if (letter(c)) {
      while (i < clean.size() && letter(static_cast<unsigned char>(clean[i]))) ++i;
      ++tokens;
      continue;
    }
    if (digit(c)) {
      ++tokens;
      ++i;
      continue;
    }
    if (c == '_') {
      while (i < clean.size() && clean[i] == '_') ++i;
      ++tokens;
      continue;
    }
    if (!space(c)) {
      while (i < clean.size()) {
        const unsigned char next = static_cast<unsigned char>(clean[i]);
        if (space(next) || letter(next) || digit(next) || next == '_') break;
        std::size_t skip = 0;
        if (contraction_at(clean, i, skip)) break;
        ++i;
      }
      ++tokens;
      continue;
    }
    ++i;
  }
  return tokens;
}

bool over_clip_limit(int tokens, int limit) { return tokens > limit; }

int caption_tokens(const Review& review, const Group& group, const std::string& caption) {
  for (const auto& row : review.tokens.rows) {
    if (row.caption == caption) return row.tokens;
  }
  (void)group;
  return clip_token_count(caption);
}

bool group_over_limit(const Review& review, const Group& group) {
  const int limit = review.tokens.limit > 0 ? review.tokens.limit : 75;
  if (over_clip_limit(caption_tokens(review, group, group.caption), limit)) return true;
  for (const auto& [file, text] : group.overrides) {
    (void)file;
    if (over_clip_limit(caption_tokens(review, group, text), limit)) return true;
  }
  return false;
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

bool flagged(const Review& review, const Group& group) {
  return group.warning || group_over_limit(review, group);
}

Progress progress(const Review& review) {
  Progress result;
  for (const auto& group : review.groups) {
    ++result.total;
    if (matches(group, Filter::Approved)) ++result.approved;
    if (flagged(review, group)) ++result.flagged;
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
  const auto& audit = root.at("token_audit");
  if (root.has("token_audit")) {
    if (!audit.is_object()) return false;
    if (audit.has("limit") && audit.at("limit").is_number())
      next.tokens.limit = static_cast<int>(audit.at("limit").number);
    if (audit.has("method") && audit.at("method").is_string())
      next.tokens.method = audit.at("method").str;
    if (audit.has("rows")) {
      if (!audit.at("rows").is_array()) return false;
      for (const auto& row : audit.at("rows").array) {
        TokenRow item;
        if (!row.at("caption").is_string() || !row.at("tokens").is_number()) return false;
        item.caption = row.at("caption").str;
        item.tokens = static_cast<int>(row.at("tokens").number);
        if (row.has("label") && row.at("label").is_string()) item.label = row.at("label").str;
        item.over_75 = row.has("over_75") && row.at("over_75").is_bool()
                           ? row.at("over_75").boolean
                           : over_clip_limit(item.tokens, next.tokens.limit);
        next.tokens.rows.push_back(std::move(item));
      }
    }
  }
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
