#include "screens/workbench/workbench_spec.hpp"

#include <cmath>
#include <set>

#include "workbench_spec_detail.hpp"

namespace rp::dashboard::workbench {

const PortSpec* ComponentSpec::find_port(const std::string& port_name) const {
  for (const auto& p : ports) {
    if (p.name == port_name) return &p;
  }
  return nullptr;
}

const ParamSpec* ComponentSpec::find_param(const std::string& param_name) const {
  for (const auto& p : params) {
    if (p.name == param_name) return &p;
  }
  return nullptr;
}

const ComponentSpec* ComponentCatalog::find(const std::string& component_id) const {
  for (const auto& c : components) {
    if (c.id == component_id) return &c;
  }
  return nullptr;
}

std::string kind_to_string(ComponentKind kind) {
  switch (kind) {
    case ComponentKind::Model: return "model";
    case ComponentKind::Layer: return "layer";
    case ComponentKind::Solver: return "solver";
    case ComponentKind::Cut: return "cut";
    case ComponentKind::Operator: return "operator";
    case ComponentKind::Optimizer: return "optimizer";
  }
  return "layer";
}

std::optional<ComponentKind> kind_from_string(const std::string& s) {
  if (s == "model") return ComponentKind::Model;
  if (s == "layer") return ComponentKind::Layer;
  if (s == "solver") return ComponentKind::Solver;
  if (s == "cut") return ComponentKind::Cut;
  if (s == "operator") return ComponentKind::Operator;
  if (s == "optimizer") return ComponentKind::Optimizer;
  return std::nullopt;
}

bool is_graph_kind(ComponentKind kind) {
  return kind == ComponentKind::Model || kind == ComponentKind::Layer;
}

bool is_solver_kind(ComponentKind kind) { return !is_graph_kind(kind); }

std::string param_type_to_string(ParamType type) {
  switch (type) {
    case ParamType::Float: return "float";
    case ParamType::Int: return "int";
    case ParamType::Bool: return "bool";
    case ParamType::Str: return "str";
    case ParamType::Categorical: return "categorical";
  }
  return "float";
}

std::optional<ParamType> param_type_from_string(const std::string& s) {
  if (s == "float") return ParamType::Float;
  if (s == "int") return ParamType::Int;
  if (s == "bool") return ParamType::Bool;
  if (s == "str") return ParamType::Str;
  if (s == "categorical") return ParamType::Categorical;
  return std::nullopt;
}

std::string port_direction_to_string(PortDirection dir) {
  return dir == PortDirection::In ? "in" : "out";
}

std::optional<PortDirection> port_direction_from_string(const std::string& s) {
  if (s == "in") return PortDirection::In;
  if (s == "out") return PortDirection::Out;
  return std::nullopt;
}

bool is_valid_l0_id(const std::string& id) {
  if (id.empty() || id.size() > 64) return false;
  if (!(id[0] >= 'a' && id[0] <= 'z')) return false;
  for (char c : id) {
    if (!((c >= 'a' && c <= 'z') || is_ascii_digit(c) || c == '_' || c == '-')) {
      return false;
    }
  }
  return true;
}

bool is_valid_l0_factory(const std::string& factory) {
  const auto colon = factory.find(':');
  if (colon == std::string::npos || colon == 0 || colon + 1 >= factory.size()) return false;
  if (factory.find(':', colon + 1) != std::string::npos) return false;
  const std::string mod = factory.substr(0, colon);
  const std::string attr = factory.substr(colon + 1);
  auto check_part = [](const std::string& part) {
    if (part.empty()) return false;
    if (!(is_ascii_alpha(part[0]) || part[0] == '_')) return false;
    for (char c : part) {
      if (!(is_word_char(c) || c == '.')) return false;
    }
    return true;
  };
  return check_part(mod) && check_part(attr);
}

std::vector<SpecIssue> validate_param_value(const ParamSpec& spec, const JsonValue& value,
                                            const std::string& path) {
  std::vector<SpecIssue> out;
  switch (spec.type) {
    case ParamType::Float: {
      if (!value.is_number() || !std::isfinite(value.as_number())) {
        out.push_back({path, "float param '" + spec.name + "' requires a finite number"});
        return out;
      }
      const double v = value.as_number();
      if (spec.low.has_value() && v < *spec.low) {
        out.push_back({path, "value " + format_double_c(v) + " is below low " +
                                 format_double_c(*spec.low)});
      }
      if (spec.high.has_value() && v > *spec.high) {
        out.push_back({path, "value " + format_double_c(v) + " is above high " +
                                 format_double_c(*spec.high)});
      }
      break;
    }
    case ParamType::Int: {
      if (!value.is_int()) {
        if (value.is_double() && std::isfinite(value.double_val) &&
            std::floor(value.double_val) == value.double_val) {
          // Accept integer-valued doubles if within bounds.
        } else {
          out.push_back({path, "int param '" + spec.name + "' requires an integer"});
          return out;
        }
      }
      const double v = value.as_number();
      if (spec.low.has_value() && v < *spec.low) {
        out.push_back({path, "value " + format_double_c(v) + " is below low " +
                                 format_double_c(*spec.low)});
      }
      if (spec.high.has_value() && v > *spec.high) {
        out.push_back({path, "value " + format_double_c(v) + " is above high " +
                                 format_double_c(*spec.high)});
      }
      break;
    }
    case ParamType::Bool:
      if (!value.is_bool()) {
        out.push_back({path, "bool param '" + spec.name + "' requires a boolean"});
      }
      break;
    case ParamType::Str:
      if (!value.is_string()) {
        out.push_back({path, "str param '" + spec.name + "' requires a string"});
      }
      break;
    case ParamType::Categorical: {
      bool found = false;
      for (const auto& ch : spec.choices) {
        if (json_values_equal(ch, value)) {
          found = true;
          break;
        }
      }
      if (!found) {
        out.push_back({path, "value for categorical param '" + spec.name +
                                 "' is not in declared choices"});
      }
      break;
    }
  }
  return out;
}

std::vector<SpecIssue> validate_component_json(const JsonValue& doc, const std::string& path) {
  std::vector<SpecIssue> out;
  if (!doc.is_object()) {
    out.push_back({path, "component must be a JSON object"});
    return out;
  }

  // schema
  const auto* schema = doc.find("schema");
  if (!schema || !schema->is_string() || schema->str_val != kComponentSchema) {
    out.push_back({ptr_join(path, "schema"),
                   std::string("schema must be '") + kComponentSchema + "'"});
  }

  // id
  const auto* id = doc.find("id");
  if (!id || !id->is_string() || !is_valid_l0_id(id->str_val)) {
    out.push_back({ptr_join(path, "id"),
                   "id must match ^[a-z][a-z0-9_-]*$ (length 1..64)"});
  }

  // kind
  const auto* kind_v = doc.find("kind");
  std::optional<ComponentKind> kind;
  if (!kind_v || !kind_v->is_string()) {
    out.push_back({ptr_join(path, "kind"), "kind must be a string"});
  } else {
    kind = kind_from_string(kind_v->str_val);
    if (!kind.has_value()) {
      out.push_back({ptr_join(path, "kind"),
                     "unknown kind '" + kind_v->str_val + "'"});
    }
  }

  // name
  const auto* name = doc.find("name");
  if (!name || !name->is_string() || name->str_val.empty() || name->str_val.size() > 120) {
    out.push_back({ptr_join(path, "name"), "name must be a non-empty string (max 120 chars)"});
  }

  // factory
  const auto* factory = doc.find("factory");
  if (!factory || !factory->is_string() || !is_valid_l0_factory(factory->str_val)) {
    out.push_back({ptr_join(path, "factory"),
                   "factory must be 'module.path:Attribute'"});
  }

  // optional origin
  if (const auto* origin = doc.find("origin"); origin && !origin->is_null()) {
    if (!origin->is_string() || !is_valid_origin(origin->str_val)) {
      out.push_back({ptr_join(path, "origin"), "origin must be 'zoo', 'optim', or 'pipeline'"});
    }
  }

  // optional tags
  if (const auto* tags = doc.find("tags"); tags && !tags->is_null()) {
    if (!tags->is_array()) {
      out.push_back({ptr_join(path, "tags"), "tags must be an array of unique strings"});
    } else {
      std::set<std::string> seen;
      for (std::size_t i = 0; i < tags->array_val.size(); ++i) {
        const auto& t = tags->array_val[i];
        if (!t.is_string() || t.str_val.empty()) {
          out.push_back({ptr_idx(ptr_join(path, "tags"), i), "tag must be a non-empty string"});
        } else if (!seen.insert(t.str_val).second) {
          out.push_back({ptr_idx(ptr_join(path, "tags"), i),
                         "duplicate tag '" + t.str_val + "'"});
        }
      }
    }
  }

  // optional description
  if (const auto* desc = doc.find("description"); desc && !desc->is_null()) {
    if (!desc->is_string() || desc->str_val.size() > 2000) {
      out.push_back({ptr_join(path, "description"), "description must be a string <= 2000 chars"});
    }
  }

  // params
  const auto* params = doc.find("params");
  if (!params || !params->is_object()) {
    out.push_back({ptr_join(path, "params"), "params must be an object"});
  } else {
    for (const auto& kv : params->object_val) {
      const std::string ppath = ptr_join(ptr_join(path, "params"), kv.first);
      const JsonValue& pv = kv.second;
      if (!pv.is_object()) {
        out.push_back({ppath, "param spec must be an object"});
        continue;
      }
      const auto* tv = pv.find("type");
      if (!tv || !tv->is_string()) {
        out.push_back({ptr_join(ppath, "type"), "param type is required"});
        continue;
      }
      auto ptype = param_type_from_string(tv->str_val);
      if (!ptype.has_value()) {
        out.push_back({ptr_join(ppath, "type"), "unknown param type '" + tv->str_val + "'"});
        continue;
      }
      const auto* low_v = pv.find("low");
      const auto* high_v = pv.find("high");
      const auto* step_v = pv.find("step");
      const auto* choices_v = pv.find("choices");
      const auto* def_v = pv.find("default");

      ParamSpec parsed_param;
      parsed_param.name = kv.first;
      parsed_param.type = *ptype;

      if (*ptype == ParamType::Float || *ptype == ParamType::Int) {
        if (!low_v || !low_v->is_number() || !std::isfinite(low_v->as_number()) ||
            !high_v || !high_v->is_number() || !std::isfinite(high_v->as_number())) {
          out.push_back({ppath, "a " + tv->str_val + " param needs finite low and high"});
        } else {
          parsed_param.low = low_v->as_number();
          parsed_param.high = high_v->as_number();
          if (*parsed_param.low > *parsed_param.high) {
            out.push_back({ppath, "low is above high"});
          }
        }
      }
      if (*ptype == ParamType::Categorical) {
        if (!choices_v || !choices_v->is_array() || choices_v->array_val.empty()) {
          out.push_back({ppath, "a categorical param needs non-empty choices"});
        } else {
          parsed_param.choices = choices_v->array_val;
        }
      }
      if (step_v && !step_v->is_null()) {
        if (!step_v->is_number() || !std::isfinite(step_v->as_number()) ||
            step_v->as_number() <= 0.0) {
          out.push_back({ptr_join(ppath, "step"), "step must be a positive finite number"});
        }
      }
      if (def_v && !def_v->is_null()) {
        auto dissues = validate_param_value(parsed_param, *def_v, ptr_join(ppath, "default"));
        out.insert(out.end(), dissues.begin(), dissues.end());
      }
    }
  }

  // ports
  const auto* ports = doc.find("ports");
  if (!ports || !ports->is_array()) {
    out.push_back({ptr_join(path, "ports"), "ports must be an array"});
  } else {
    std::set<std::string> port_names;
    int ins = 0;
    int outs = 0;
    for (std::size_t i = 0; i < ports->array_val.size(); ++i) {
      const std::string ppath = ptr_idx(ptr_join(path, "ports"), i);
      const JsonValue& pv = ports->array_val[i];
      if (!pv.is_object()) {
        out.push_back({ppath, "port must be an object"});
        continue;
      }
      const auto* pname = pv.find("name");
      if (!pname || !pname->is_string() || !is_valid_l0_id(pname->str_val)) {
        out.push_back({ptr_join(ppath, "name"), "port name must match ^[a-z][a-z0-9_-]*$"});
      } else if (!port_names.insert(pname->str_val).second) {
        out.push_back({ptr_join(path, "ports"), "duplicate port name '" + pname->str_val + "'"});
      }
      const auto* dir_v = pv.find("direction");
      if (!dir_v || !dir_v->is_string()) {
        out.push_back({ptr_join(ppath, "direction"), "port direction must be 'in' or 'out'"});
      } else {
        auto d = port_direction_from_string(dir_v->str_val);
        if (!d.has_value()) {
          out.push_back({ptr_join(ppath, "direction"), "port direction must be 'in' or 'out'"});
        } else if (*d == PortDirection::In) {
          ++ins;
        } else {
          ++outs;
        }
      }
      const auto* dtype_v = pv.find("dtype");
      if (!dtype_v || !dtype_v->is_string() || dtype_v->str_val.empty()) {
        out.push_back({ptr_join(ppath, "dtype"), "port dtype must be a non-empty string"});
      }
      if (const auto* shape_v = pv.find("shape"); shape_v && !shape_v->is_null()) {
        if (!shape_v->is_array()) {
          out.push_back({ptr_join(ppath, "shape"), "port shape must be an array"});
        } else {
          for (std::size_t d = 0; d < shape_v->array_val.size(); ++d) {
            const auto& dim = shape_v->array_val[d];
            if (dim.is_null()) continue;
            if (!dim.is_int() || dim.int_val <= 0) {
              out.push_back({ptr_idx(ptr_join(ppath, "shape"), d),
                             "shape dim must be a positive integer or null (not 0)"});
            }
          }
        }
      }
    }
    if (kind.has_value()) {
      if (is_graph_kind(*kind)) {
        if (ins < 1 || outs < 1) {
          out.push_back({ptr_join(path, "ports"),
                         "a " + kind_to_string(*kind) +
                             " needs at least one 'in' and one 'out' port"});
        }
      } else if (!ports->array_val.empty()) {
        out.push_back({ptr_join(path, "ports"),
                       "a " + kind_to_string(*kind) +
                           " is invoked by factory and declares no ports"});
      }
    }
  }

  return out;
}

std::vector<SpecIssue> validate_catalog_json(const JsonValue& doc, const std::string& path) {
  std::vector<SpecIssue> out;
  if (!doc.is_object()) {
    out.push_back({path, "catalog must be a JSON object"});
    return out;
  }
  const auto* schema = doc.find("schema");
  if (!schema || !schema->is_string() || schema->str_val != kCatalogSchema) {
    out.push_back({ptr_join(path, "schema"),
                   std::string("schema must be '") + kCatalogSchema + "'"});
  }
  if (const auto* name = doc.find("name"); name && !name->is_null()) {
    if (!name->is_string() || name->str_val.empty()) {
      out.push_back({ptr_join(path, "name"), "catalog name must be a non-empty string"});
    }
  }
  const auto* comps = doc.find("components");
  if (!comps || !comps->is_array() || comps->array_val.empty()) {
    out.push_back({ptr_join(path, "components"),
                   "components must be a non-empty array of rp-component@1 documents"});
    return out;
  }
  std::set<std::string> seen_ids;
  for (std::size_t i = 0; i < comps->array_val.size(); ++i) {
    const std::string cpath = ptr_idx(ptr_join(path, "components"), i);
    auto sub = validate_component_json(comps->array_val[i], cpath);
    out.insert(out.end(), sub.begin(), sub.end());
    if (const auto* id = comps->array_val[i].find("id"); id && id->is_string()) {
      if (!seen_ids.insert(id->str_val).second) {
        out.push_back({cpath, "duplicate component id '" + id->str_val + "'"});
      }
    }
  }
  return out;
}

}  // namespace rp::dashboard::workbench
