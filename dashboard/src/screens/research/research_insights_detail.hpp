#pragma once

#include "research_insights.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <regex>
#include <set>
#include "core/json/json_lite.hpp"

namespace rp::dashboard::research {
namespace jl = rp::dashboard::json_lite;

namespace detail_research_insights {


inline std::string lower(std::string_view s) {
  std::string out(s);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

inline std::string trim(std::string_view s) {
  size_t b = 0;
  size_t e = s.size();
  while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
  while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
  return std::string(s.substr(b, e - b));
}

inline std::string str_of(const jl::Value& obj, std::string_view key) {
  const auto* v = obj.find(key);
  return v && v->is_string() ? v->str_val : std::string();
}

inline SplitScore parse_split(const jl::Value* v) {
  SplitScore s;
  if (!v || !v->is_object()) return s;
  const auto* value = v->find("value");
  if (!value || !value->is_number()) return s;
  s.present = true;
  s.value = value->double_val;
  if (const auto* d = v->find("delta"); d && d->is_number()) s.delta = d->double_val;
  s.delta_from = str_of(*v, "delta_from");
  return s;
}

inline SlotInfo slot_of(const jl::Value* v) {
  SlotInfo s;
  if (!v || !v->is_object()) return s;
  if (const auto* i = v->find("index"); i && i->is_number()) s.index = static_cast<int>(i->int_val);
  s.url = str_of(*v, "url");
  if (const auto* c = v->find("cuda")) {
    if (c->is_string()) s.cuda = c->str_val;
    else if (c->is_number()) s.cuda = std::to_string(c->int_val);
  }
  s.render_mode = str_of(*v, "render_mode");
  s.known = s.index.has_value() || !s.url.empty();
  return s;
}

inline SigLabel split_label_of(const jl::Value* splits, std::string_view split) {
  if (!splits || !splits->is_object()) return SigLabel::None;
  const SigLabel l = sig_label_from(str_of(*splits, split));
  return l == SigLabel::Mixed ? SigLabel::None : l;
}

inline bool parse_root(std::string_view json, jl::Value& root, std::string* error) {
  if (!jl::parse(json, root)) {
    if (error) *error = "invalid JSON";
    return false;
  }
  return true;
}

// Compare optionals with "missing last" in both directions.
template <typename T>
inline int cmp_missing_last(const std::optional<T>& a, const std::optional<T>& b, bool ascending) {
  if (!a && !b) return 0;
  if (!a) return 1;
  if (!b) return -1;
  if (*a == *b) return 0;
  const bool less = *a < *b;
  return (less == ascending) ? -1 : 1;
}

inline std::optional<double> value_of(const SplitScore& s) {
  return s.present ? std::optional<double>(s.value) : std::nullopt;
}

inline std::string replace_all(std::string s, std::string_view from, std::string_view to) {
  size_t pos = 0;
  while ((pos = s.find(from, pos)) != std::string::npos) {
    s.replace(pos, from.size(), to);
    pos += to.size();
  }
  return s;
}

}  // namespace detail_research_insights

}  // namespace rp::dashboard::research
