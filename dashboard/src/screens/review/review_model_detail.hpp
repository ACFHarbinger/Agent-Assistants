// Internal helpers shared by the review_model*.cpp files.
#pragma once


#include <algorithm>
#include <cctype>
#include <regex>

#include "review_model.hpp"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"

namespace rp::dashboard::review {


// Defined in review_model.cpp.
const Verdict* find_verdict(const VerdictIndex& verdicts, const std::string& rel,
                            const std::optional<std::string>& worktree);

namespace detail_review_model {

inline std::string lower(std::string value) {  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return value;
}

inline std::optional<std::string> optional_string(const JsonValue& v) {
  if (!v.is_string() || v.str.empty()) return std::nullopt;
  return v.str;
}

inline Kind kind_for_type_filter(TypeFilter filter) {
  switch (filter) {
    case TypeFilter::Video: return Kind::Video;
    case TypeFilter::Model: return Kind::Model;
    case TypeFilter::Image:
    case TypeFilter::All: return Kind::Image;
  }
  return Kind::Image;
}

inline Kind kind_from_server(const std::string& raw) {
  if (raw == "video") return Kind::Video;
  if (raw == "model") return Kind::Model;
  return Kind::Image;
}

inline Verdict verdict_from_json(const JsonValue& v) {
  Verdict out;
  out.verdict = v.at("verdict").as_string();
  out.note = v.at("note").as_string();
  out.watched_all = v.at("watched_all").as_bool();
  out.wrong_for_character = v.at("wrong_for_character").as_bool();
  out.sha256 = v.at("sha256").as_string();
  out.revision = v.at("revision").as_string();
  out.op_id = v.at("op_id").as_string();
  out.cleared = v.at("cleared").as_bool();
  out.ts = v.at("ts").as_int();
  const JsonValue& score = v.at("score");
  if (score.is_number()) {
    out.has_score = true;
    out.score = static_cast<int>(score.as_int());
  }
  return out;
}

}  // namespace detail_review_model
using namespace detail_review_model;

namespace detail_review_model {

inline std::string with_query(const std::string& path, const std::vector<std::pair<std::string, std::string>>& params) {
  std::string out = path;
  bool first = true;
  for (const auto& [key, value] : params) {
    if (value.empty()) continue;  // optional params are omitted, like the web helpers
    out += first ? "?" : "&";
    first = false;
    out += key + "=" + url_encode(value);
  }
  return out;
}

inline JsonValue json_opt_string(const std::optional<std::string>& value) {
  return value.has_value() ? JsonValue::make_string(*value) : JsonValue();
}

}  // namespace detail_review_model
using namespace detail_review_model;

}  // namespace rp::dashboard::review

#pragma GCC diagnostic pop
