#pragma once

#include "screens/research/graphs/research_graphs_core.hpp"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <limits>
#include <set>
#include <system_error>
#include <utility>

namespace rp::dashboard::research_graphs {

namespace detail_research_graphs_core {


inline std::string lower(std::string s) {
  for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

inline bool contains(const std::string& hay, const char* needle) { return hay.find(needle) != std::string::npos; }

inline std::string trim(const std::string& s) {
  size_t b = 0, e = s.size();
  while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
  while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
  return s.substr(b, e - b);
}

inline bool all_digits(const std::string& s) {
  if (s.empty()) return false;
  return std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; });
}

inline bool parse_ll(const std::string& s, long long* out) {
  auto r = std::from_chars(s.data(), s.data() + s.size(), *out);
  return r.ec == std::errc() && r.ptr == s.data() + s.size();
}

inline bool to_double(const std::string& s, double* out) {
  auto r = std::from_chars(s.data(), s.data() + s.size(), *out);
  return r.ec == std::errc() && r.ptr == s.data() + s.size();
}

// A well-formed link: [string node id, integer output index].
inline bool is_link_value(const JsonValue& v) {
  return v.is_array() && v.items.size() == 2 && v.items[0].is_string() && v.items[1].is_number() &&
         v.items[1].is_integer_literal();
}

// Two-element arrays that look like an attempted link but are not valid.
inline bool is_malformed_link(const JsonValue& v) {
  if (!v.is_array() || v.items.size() != 2 || is_link_value(v)) return false;
  const auto& a = v.items[0];
  const auto& b = v.items[1];
  if (a.is_string() && b.is_number()) return true;                         // ["4", 0.5]
  if (a.is_number() && a.is_integer_literal() && b.is_number()) return true;  // [4, 0]
  if (a.is_string() && b.is_string() && all_digits(b.text)) return true;   // ["4", "0"]
  return false;
}

inline LiteralType literal_type_of(const JsonValue& v) {
  switch (v.kind) {
    case JsonValue::Kind::Null: return LiteralType::Null;
    case JsonValue::Kind::Bool: return LiteralType::Bool;
    case JsonValue::Kind::Number: return v.is_integer_literal() ? LiteralType::Int : LiteralType::Float;
    case JsonValue::Kind::String: return LiteralType::String;
    default: return LiteralType::Other;
  }
}

inline std::string display_of(const JsonValue& v) {
  switch (v.kind) {
    case JsonValue::Kind::String: return v.text;
    case JsonValue::Kind::Number: return v.text;
    case JsonValue::Kind::Bool: return v.boolean ? "true" : "false";
    case JsonValue::Kind::Null: return "null";
    default: return compact_json(v);
  }
}

inline GraphInput make_input(const std::string& name, const JsonValue& v) {
  GraphInput in;
  in.name = name;
  if (is_link_value(v)) {
    in.is_link = true;
    in.link_node = v.items[0].text;
    long long idx = 0;
    if (!parse_ll(v.items[1].text, &idx)) idx = std::numeric_limits<long long>::max();
    in.link_output = idx;
    return in;
  }
  in.type = literal_type_of(v);
  in.display = display_of(v);
  return in;
}

inline std::string choice_text(const JsonValue& v) { return v.is_string() ? v.text : compact_json(v); }

inline void read_opts(const JsonValue* opts, InputSpec* spec) {
  if (!opts || !opts->is_object()) return;
  double d = 0;
  if (const auto* m = opts->find("min"); m && m->is_number() && to_double(m->text, &d)) {
    spec->has_min = true;
    spec->min = d;
  }
  if (const auto* m = opts->find("max"); m && m->is_number() && to_double(m->text, &d)) {
    spec->has_max = true;
    spec->max = d;
  }
  if (const auto* m = opts->find("step"); m && m->is_number() && to_double(m->text, &d)) spec->step = d;
  if (const auto* m = opts->find("multiline"); m && m->is_bool()) spec->multiline = m->boolean;
  if (const auto* m = opts->find("options"); m && m->is_array()) {
    for (const auto& c : m->items) spec->choices.push_back(choice_text(c));
  }
}

inline void read_input_group(const JsonValue* group, bool required, ClassSpec* cls) {
  if (!group || !group->is_object()) return;
  for (const auto& [name, def] : group->members) {
    InputSpec spec;
    spec.name = name;
    spec.required = required;
    if (def.is_array() && !def.items.empty()) {
      const JsonValue& t = def.items[0];
      if (t.is_string()) {
        spec.type = t.text;
      } else if (t.is_array()) {
        spec.type = "COMBO";
        for (const auto& c : t.items) spec.choices.push_back(choice_text(c));
      }
      if (def.items.size() > 1) read_opts(&def.items[1], &spec);
    } else if (def.is_string()) {
      spec.type = def.text;
    }
    cls->inputs.push_back(std::move(spec));
  }
}


inline bool types_compatible(const std::string& want, const std::string& have) {
  if (want.empty() || have.empty() || want == "*" || have == "*") return true;
  if (want == have) return true;
  // Unions such as "IMAGE,MASK".
  auto split = [](const std::string& s) {
    std::vector<std::string> out;
    size_t b = 0;
    while (b <= s.size()) {
      size_t e = s.find(',', b);
      if (e == std::string::npos) e = s.size();
      out.push_back(s.substr(b, e - b));
      b = e + 1;
    }
    return out;
  };
  for (const auto& w : split(want)) {
    for (const auto& h : split(have)) {
      if (w == h) return true;
    }
  }
  return false;
}

// Kahn's algorithm; returns ids that sit on or behind a cycle, in doc order.
inline std::vector<std::string> nodes_in_cycles(const Workflow& wf) {
  const auto& nodes = wf.nodes();
  std::map<std::string, int> indeg;
  std::map<std::string, std::vector<std::string>> succ;
  for (const auto& n : nodes) indeg[n.id] = 0;
  std::set<std::pair<std::string, std::string>> seen;
  for (const auto& e : wf.edges()) {
    if (!indeg.count(e.from_node) || !seen.insert({e.from_node, e.to_node}).second) continue;
    succ[e.from_node].push_back(e.to_node);
    ++indeg[e.to_node];
  }
  std::vector<std::string> q;
  for (const auto& [id, d] : indeg) {
    if (d == 0) q.push_back(id);
  }
  while (!q.empty()) {
    const std::string id = q.back();
    q.pop_back();
    for (const auto& s : succ[id]) {
      if (--indeg[s] == 0) q.push_back(s);
    }
  }
  std::vector<std::string> out;
  for (const auto& n : nodes) {
    if (indeg[n.id] > 0) out.push_back(n.id);
  }
  return out;
}


}  // namespace detail_research_graphs_core

}  // namespace rp::dashboard::research_graphs
