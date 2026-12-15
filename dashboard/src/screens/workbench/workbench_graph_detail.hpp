// Internal helpers shared by the workbench_graph*.cpp files.
#pragma once

#include "screens/workbench/workbench_graph.hpp"

#include <algorithm>
#include <queue>
#include <set>

#include "screens/workbench/workbench_graph.hpp"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"

namespace rp::dashboard::workbench {


namespace detail_workbench_graph {

inline bool is_valid_solver_role(const std::string& role) {
  return role == "uses_cut" || role == "uses_operator" || role == "uses_optimizer" ||
         role == "sub_solver";
}

inline bool role_matches_kind(const std::string& role, ComponentKind target) {
  if (role == "uses_cut") return target == ComponentKind::Cut;
  if (role == "uses_operator") return target == ComponentKind::Operator;
  if (role == "uses_optimizer") return target == ComponentKind::Optimizer;
  if (role == "sub_solver") return target == ComponentKind::Solver;
  return false;
}

inline std::string format_shape(const PortSpec& p) {
  if (!p.has_shape) return "any";
  std::string out = "[";
  for (std::size_t i = 0; i < p.shape.size(); ++i) {
    if (i > 0) out += ", ";
    out += p.shape[i].has_value() ? format_int_c(*p.shape[i]) : "?";
  }
  out += "]";
  return out;
}

inline std::string format_param_hint(const ParamSpec& ps) {
  if (ps.type == ParamType::Float || ps.type == ParamType::Int) {
    std::string h = "Set '" + ps.name + "' to a " + param_type_to_string(ps.type);
    if (ps.low.has_value() && ps.high.has_value()) {
      h += " in [" + format_double_c(*ps.low) + ", " + format_double_c(*ps.high) + "]";
    }
    if (ps.default_value.has_value()) {
      h += " (default " + dump_json(*ps.default_value, 0) + ")";
    }
    return h;
  }
  if (ps.type == ParamType::Categorical && !ps.choices.empty()) {
    std::string h = "Choose one of: ";
    for (std::size_t i = 0; i < ps.choices.size(); ++i) {
      if (i > 0) h += ", ";
      h += ps.choices[i].is_string() ? ps.choices[i].str_val : dump_json(ps.choices[i], 0);
    }
    return h;
  }
  return "Provide a valid " + param_type_to_string(ps.type) + " value for '" + ps.name + "'";
}

inline JsonValue params_map_to_json(const std::map<std::string, JsonValue>& params) {
  JsonValue obj = JsonValue::make_object();
  for (const auto& kv : params) obj.set(kv.first, kv.second);
  return obj;
}

}  // namespace detail_workbench_graph
using namespace detail_workbench_graph;

}  // namespace rp::dashboard::workbench

#pragma GCC diagnostic pop
