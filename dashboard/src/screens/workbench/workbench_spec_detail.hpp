// Internal helpers shared by the workbench_spec*.cpp files.
#pragma once

#include "screens/workbench/workbench_spec.hpp"

#include <cmath>
#include <set>

#include "screens/workbench/workbench_spec.hpp"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"

namespace rp::dashboard::workbench {


namespace detail_workbench_spec {

inline bool is_ascii_alpha(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

inline bool is_ascii_digit(char c) { return c >= '0' && c <= '9'; }

inline bool is_word_char(char c) { return is_ascii_alpha(c) || is_ascii_digit(c) || c == '_'; }

inline std::string ptr_join(const std::string& base, const std::string& key) {
  return base + "." + key;
}

inline std::string ptr_idx(const std::string& base, std::size_t idx) {
  return base + "[" + format_int_c(static_cast<std::int64_t>(idx)) + "]";
}

inline bool json_values_equal(const JsonValue& a, const JsonValue& b) {
  if (a.type != b.type) {
    if (a.is_number() && b.is_number()) return a.as_number() == b.as_number();
    return false;
  }
  switch (a.type) {
    case JsonValue::Type::Null: return true;
    case JsonValue::Type::Bool: return a.bool_val == b.bool_val;
    case JsonValue::Type::Int: return a.int_val == b.int_val;
    case JsonValue::Type::Double: return a.double_val == b.double_val;
    case JsonValue::Type::String: return a.str_val == b.str_val;
    case JsonValue::Type::Array:
      if (a.array_val.size() != b.array_val.size()) return false;
      for (std::size_t i = 0; i < a.array_val.size(); ++i) {
        if (!json_values_equal(a.array_val[i], b.array_val[i])) return false;
      }
      return true;
    case JsonValue::Type::Object:
      if (a.object_val.size() != b.object_val.size()) return false;
      for (const auto& kv : a.object_val) {
        const JsonValue* other = b.find(kv.first);
        if (!other || !json_values_equal(kv.second, *other)) return false;
      }
      return true;
  }
  return false;
}

inline bool is_valid_origin(const std::string& s) {
  return s == "zoo" || s == "optim" || s == "pipeline";
}

}  // namespace detail_workbench_spec
using namespace detail_workbench_spec;

namespace detail_workbench_spec {

inline ParamSpec p_int(std::string name, std::int64_t lo, std::int64_t hi, std::int64_t def,
                std::int64_t step = 1, std::string doc = "") {
  ParamSpec p;
  p.name = std::move(name);
  p.type = ParamType::Int;
  p.low = static_cast<double>(lo);
  p.high = static_cast<double>(hi);
  p.step = static_cast<double>(step);
  p.default_value = JsonValue::make_int(def);
  p.doc = std::move(doc);
  return p;
}

inline ParamSpec p_float(std::string name, double lo, double hi, double def, double step = 0.01,
                  bool log = false, std::string doc = "") {
  ParamSpec p;
  p.name = std::move(name);
  p.type = ParamType::Float;
  p.low = lo;
  p.high = hi;
  p.step = step;
  p.log = log;
  p.default_value = JsonValue::make_double(def);
  p.doc = std::move(doc);
  return p;
}

inline ParamSpec p_bool(std::string name, bool def, std::string doc = "") {
  ParamSpec p;
  p.name = std::move(name);
  p.type = ParamType::Bool;
  p.default_value = JsonValue::make_bool(def);
  p.doc = std::move(doc);
  return p;
}

inline ParamSpec p_cat(std::string name, std::vector<std::string> choices, std::string def,
                std::string doc = "") {
  ParamSpec p;
  p.name = std::move(name);
  p.type = ParamType::Categorical;
  for (auto& ch : choices) p.choices.push_back(JsonValue::make_string(std::move(ch)));
  p.default_value = JsonValue::make_string(std::move(def));
  p.doc = std::move(doc);
  return p;
}

inline PortSpec make_port(std::string name, PortDirection dir, std::string dtype,
                   std::vector<std::optional<std::int64_t>> shape, bool optional = false) {
  PortSpec pt;
  pt.name = std::move(name);
  pt.direction = dir;
  pt.dtype = std::move(dtype);
  pt.optional = optional;
  pt.has_shape = !shape.empty();
  pt.shape = std::move(shape);
  return pt;
}

}  // namespace detail_workbench_spec
using namespace detail_workbench_spec;

}  // namespace rp::dashboard::workbench

#pragma GCC diagnostic pop
