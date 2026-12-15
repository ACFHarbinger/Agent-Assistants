#include "screens/workbench/workbench_graph.hpp"

#include <algorithm>
#include <queue>
#include <set>

#include "workbench_graph_detail.hpp"

namespace rp::dashboard::workbench {

std::vector<ValidationIssue> validate_graph(const WorkbenchGraph& graph,
                                            const ComponentCatalog& catalog) {
  std::vector<ValidationIssue> out;
  if (graph.nodes.empty()) {
    out.push_back({IssueSeverity::Error, "", "", "$.nodes",
                   "graph has no nodes; add at least one component",
                   "Double-click a component in the L0 palette or click Starter."});
    return out;
  }

  std::set<std::string> node_ids;
  std::map<std::string, const ComponentSpec*> node_specs;
  int solver_roots = 0;

  for (const auto& n : graph.nodes) {
    const std::string npath = "$.nodes." + n.id;
    if (n.id.empty()) {
      out.push_back({IssueSeverity::Error, n.id, "", npath, "node id must be non-empty",
                     "Assign a unique instance id such as 'n1'."});
    } else if (!node_ids.insert(n.id).second) {
      out.push_back({IssueSeverity::Error, n.id, "", npath, "duplicate node id '" + n.id + "'",
                     "Rename one of the duplicate node instances."});
    }
    const ComponentSpec* spec = catalog.find(n.component_id);
    if (!spec) {
      out.push_back({IssueSeverity::Error, n.id, "", npath + ".component_id",
                     "unknown component '" + n.component_id + "' not in L0 catalog",
                     "Load the matching rp-component-catalog@1 JSON or replace this node."});
      continue;
    }
    node_specs[n.id] = spec;

    // Mode / kind compatibility.
    if (graph.mode == WorkbenchMode::MlModel && !is_graph_kind(spec->kind)) {
      out.push_back({IssueSeverity::Error, n.id, "", npath + ".kind",
                     "component '" + spec->id + "' (kind '" + kind_to_string(spec->kind) +
                         "') cannot be placed in ML-Model mode; use Solver mode",
                     "Switch to Solver mode or remove this non-tensor component."});
    } else if (graph.mode == WorkbenchMode::Solver && !is_solver_kind(spec->kind)) {
      out.push_back({IssueSeverity::Error, n.id, "", npath + ".kind",
                     "component '" + spec->id + "' (kind '" + kind_to_string(spec->kind) +
                         "') cannot be placed in Solver mode; use ML-Model mode",
                     "Switch to ML-Model mode or remove this layer/model component."});
    }

    if (spec->kind == ComponentKind::Solver || spec->kind == ComponentKind::Optimizer) {
      ++solver_roots;
    }

    // Validate param values against L0 ParamSpec bounds & types.
    for (const auto& kv : n.params) {
      const ParamSpec* ps = spec->find_param(kv.first);
      if (!ps) {
        out.push_back({IssueSeverity::Warning, n.id, "", npath + ".params." + kv.first,
                       "unknown param '" + kv.first + "' for component '" + spec->id + "'",
                       "Remove extra param or check the L0 component spec."});
        continue;
      }
      auto pissues = validate_param_value(*ps, kv.second, npath + ".params." + kv.first);
      const std::string hint = format_param_hint(*ps);
      for (auto& pi : pissues) {
        out.push_back({IssueSeverity::Error, n.id, "", pi.path, pi.message, hint});
      }
    }
    for (const auto& ps : spec->params) {
      if (!n.params.count(ps.name) && !ps.default_value.has_value()) {
        out.push_back({IssueSeverity::Error, n.id, "", npath + ".params." + ps.name,
                       "missing required param '" + ps.name + "'", format_param_hint(ps)});
      }
    }
  }

  std::set<std::string> edge_ids;
  std::set<std::pair<std::string, std::string>> driven_inputs;
  std::set<std::string> nodes_with_in;
  std::set<std::string> nodes_with_out;

  for (const auto& e : graph.edges) {
    const std::string epath = "$.edges." + e.id;
    if (e.id.empty()) {
      out.push_back({IssueSeverity::Error, "", e.id, epath, "edge id must be non-empty",
                     "Assign a unique edge id such as 'e1'."});
    } else if (!edge_ids.insert(e.id).second) {
      out.push_back({IssueSeverity::Error, "", e.id, epath, "duplicate edge id '" + e.id + "'",
                     "Remove or rename the duplicate edge."});
    }
    if (e.from_node == e.to_node) {
      out.push_back({IssueSeverity::Error, e.from_node, e.id, epath, "self-loop edge is invalid",
                     "Delete the self-loop edge; graphs must be acyclic."});
      continue;
    }
    const auto from_it = node_specs.find(e.from_node);
    const auto to_it = node_specs.find(e.to_node);
    if (from_it == node_specs.end()) {
      out.push_back({IssueSeverity::Error, e.from_node, e.id, epath + ".from_node",
                     "edge references unknown source node '" + e.from_node + "'",
                     "Delete this dangling edge."});
      continue;
    }
    if (to_it == node_specs.end()) {
      out.push_back({IssueSeverity::Error, e.to_node, e.id, epath + ".to_node",
                     "edge references unknown target node '" + e.to_node + "'",
                     "Delete this dangling edge."});
      continue;
    }
    const ComponentSpec* from_spec = from_it->second;
    const ComponentSpec* to_spec = to_it->second;
    nodes_with_out.insert(e.from_node);
    nodes_with_in.insert(e.to_node);

    // L0 ports rule: solver/cut/operator/optimizer declare NO ports, so any port edge to/from
    // them is a spec error in EITHER mode.
    if ((!e.from_port.empty() && is_solver_kind(from_spec->kind)) ||
        (!e.to_port.empty() && is_solver_kind(to_spec->kind))) {
      out.push_back({IssueSeverity::Error, e.to_node, e.id, epath,
                     "L0 spec error: solver/cut/operator/optimizer components declare no ports "
                     "and cannot carry port edges",
                     "Use a portless composition link (role: uses_cut / uses_operator / "
                     "uses_optimizer / sub_solver) instead of a port edge."});
      continue;
    }

    if (graph.mode == WorkbenchMode::MlModel) {
      const PortSpec* fp = from_spec->find_port(e.from_port);
      const PortSpec* tp = to_spec->find_port(e.to_port);
      if (!fp) {
        out.push_back({IssueSeverity::Error, e.from_node, e.id, epath + ".from_port",
                       "source node '" + e.from_node + "' has no port '" + e.from_port + "'",
                       "Reconnect from one of '" + from_spec->id + "'s declared 'out' ports."});
        continue;
      }
      if (!tp) {
        out.push_back({IssueSeverity::Error, e.to_node, e.id, epath + ".to_port",
                       "target node '" + e.to_node + "' has no port '" + e.to_port + "'",
                       "Reconnect to one of '" + to_spec->id + "'s declared 'in' ports."});
        continue;
      }
      std::string reason;
      if (!ports_compatible(*fp, *tp, &reason)) {
        out.push_back({IssueSeverity::Error, e.to_node, e.id, epath,
                       "incompatible port connection (" + e.from_node + "." + e.from_port +
                           " -> " + e.to_node + "." + e.to_port + "): " + reason,
                       "Match port dtypes and tensor ranks (" + fp->dtype + " " +
                           format_shape(*fp) + " vs " + tp->dtype + " " + format_shape(*tp) +
                           ") or insert a conversion layer."});
      }
      if (!driven_inputs.insert({e.to_node, e.to_port}).second) {
        out.push_back({IssueSeverity::Error, e.to_node, e.id, epath + ".to_port",
                       "input port '" + e.to_node + "." + e.to_port +
                           "' already has an incoming edge",
                       "Delete one of the duplicate incoming edges into this input port."});
      }
    } else {
      // Solver mode: composition links from solver/optimizer -> cut/operator/optimizer/solver.
      if (from_spec->kind != ComponentKind::Solver &&
          from_spec->kind != ComponentKind::Optimizer) {
        out.push_back({IssueSeverity::Error, e.from_node, e.id, epath + ".from_node",
                       "solver link source '" + e.from_node + "' must be a solver or optimizer",
                       "Drag composition links starting from a 'solver' or 'optimizer' node."});
      }
      if (!is_valid_solver_role(e.role)) {
        out.push_back({IssueSeverity::Error, e.from_node, e.id, epath + ".role",
                       "invalid solver link role '" + e.role + "'",
                       "Expected role '" + default_solver_role(to_spec->kind) + "'."});
      } else if (!role_matches_kind(e.role, to_spec->kind)) {
        out.push_back({IssueSeverity::Error, e.to_node, e.id, epath + ".role",
                       "link role '" + e.role + "' does not match target kind '" +
                           kind_to_string(to_spec->kind) + "'",
                       "Use role '" + default_solver_role(to_spec->kind) + "' for a '" +
                           kind_to_string(to_spec->kind) + "' component."});
      }
    }
  }

  // Validate sub-graph group membership.
  std::set<std::string> group_ids;
  for (const auto& g : graph.groups) {
    const std::string gpath = "$.groups." + g.id;
    if (g.id.empty() || !group_ids.insert(g.id).second) {
      out.push_back({IssueSeverity::Error, "", "", gpath,
                     "duplicate or empty sub-graph group id '" + g.id + "'",
                     "Ungroup and recreate the sub-graph."});
    }
    for (const auto& nid : g.node_ids) {
      if (!node_ids.count(nid)) {
        out.push_back({IssueSeverity::Warning, "", "", gpath,
                       "sub-graph '" + g.label + "' references missing node '" + nid + "'",
                       "Ungroup or re-save to prune missing node references."});
      }
    }
  }

  // Cycle check (both ML-Model DAG and Solver composition must be acyclic).
  if (topological_order(graph).empty()) {
    out.push_back({IssueSeverity::Error, "", "", "$.edges",
                   "graph contains a cycle; graphs must be acyclic (DAG)",
                   "Select and delete one back-edge to break the cycle."});
  }

  if (graph.mode == WorkbenchMode::Solver) {
    if (solver_roots == 0) {
      out.push_back({IssueSeverity::Error, "", "", "$.nodes",
                     "solver graph needs at least one root 'solver' or 'optimizer' component",
                     "Add a solver (e.g. alns_solver) or optimizer (e.g. sa_optimizer)."});
    }
    for (const auto& n : graph.nodes) {
      auto it = node_specs.find(n.id);
      if (it == node_specs.end()) continue;
      if ((it->second->kind == ComponentKind::Cut ||
           it->second->kind == ComponentKind::Operator) &&
          !nodes_with_in.count(n.id)) {
        out.push_back({IssueSeverity::Warning, n.id, "", "$.nodes." + n.id,
                       kind_to_string(it->second->kind) + " '" + n.label +
                           "' is not linked to any solver or optimizer",
                       "Drag from a solver/optimizer bottom pin to attach this component."});
      }
    }
  } else {
    if (graph.nodes.size() > 1) {
      for (const auto& n : graph.nodes) {
        if (!nodes_with_in.count(n.id) && !nodes_with_out.count(n.id)) {
          out.push_back({IssueSeverity::Warning, n.id, "", "$.nodes." + n.id,
                         "node '" + n.label + "' is disconnected",
                         "Wire an input or output port to connect this node into the DAG."});
        }
      }
    }
  }

  return out;
}

bool has_errors(const std::vector<ValidationIssue>& issues) {
  for (const auto& i : issues) {
    if (i.severity == IssueSeverity::Error) return true;
  }
  return false;
}

void auto_layout(WorkbenchGraph& graph) {
  if (graph.nodes.empty()) return;
  auto order = topological_order(graph);
  if (order.empty()) {
    for (const auto& n : graph.nodes) order.push_back(n.id);
  }
  std::map<std::string, int> depth;
  for (const auto& id : order) depth[id] = 0;
  for (const auto& id : order) {
    for (const auto& e : graph.edges) {
      if (e.from_node == id && depth.count(e.to_node)) {
        depth[e.to_node] = std::max(depth[e.to_node], depth[id] + 1);
      }
    }
  }
  std::map<int, std::vector<std::string>> layers;
  for (const auto& id : order) layers[depth[id]].push_back(id);

  for (const auto& kv : layers) {
    const int layer = kv.first;
    const auto& ids = kv.second;
    for (std::size_t idx = 0; idx < ids.size(); ++idx) {
      if (auto* n = graph.find_node_mut(ids[idx])) {
        if (graph.mode == WorkbenchMode::MlModel) {
          n->x = 40.0 + static_cast<double>(layer) * 260.0;
          n->y = 40.0 + static_cast<double>(idx) * 150.0;
        } else {
          n->x = 40.0 + static_cast<double>(idx) * 250.0;
          n->y = 40.0 + static_cast<double>(layer) * 170.0;
        }
      }
    }
  }
}

JsonValue graph_to_json(const WorkbenchGraph& graph) {
  JsonValue doc = JsonValue::make_object();
  doc.set("schema", JsonValue::make_string(kGraphSchema));
  doc.set("mode", JsonValue::make_string(mode_to_string(graph.mode)));
  doc.set("name", JsonValue::make_string(graph.name));

  JsonValue nodes = JsonValue::make_array();
  for (const auto& n : graph.nodes) {
    JsonValue no = JsonValue::make_object();
    no.set("id", JsonValue::make_string(n.id));
    no.set("component_id", JsonValue::make_string(n.component_id));
    no.set("label", JsonValue::make_string(n.label));
    no.set("x", JsonValue::make_double(n.x));
    no.set("y", JsonValue::make_double(n.y));
    no.set("params", params_map_to_json(n.params));
    nodes.array_val.push_back(std::move(no));
  }
  doc.set("nodes", std::move(nodes));

  JsonValue edges = JsonValue::make_array();
  for (const auto& e : graph.edges) {
    JsonValue eo = JsonValue::make_object();
    eo.set("id", JsonValue::make_string(e.id));
    eo.set("from_node", JsonValue::make_string(e.from_node));
    eo.set("to_node", JsonValue::make_string(e.to_node));
    if (!e.from_port.empty()) eo.set("from_port", JsonValue::make_string(e.from_port));
    if (!e.to_port.empty()) eo.set("to_port", JsonValue::make_string(e.to_port));
    if (!e.role.empty()) eo.set("role", JsonValue::make_string(e.role));
    edges.array_val.push_back(std::move(eo));
  }
  doc.set("edges", std::move(edges));

  if (!graph.groups.empty()) {
    JsonValue groups = JsonValue::make_array();
    for (const auto& g : graph.groups) {
      JsonValue go = JsonValue::make_object();
      go.set("id", JsonValue::make_string(g.id));
      go.set("label", JsonValue::make_string(g.label));
      go.set("collapsed", JsonValue::make_bool(g.collapsed));
      go.set("color", JsonValue::make_string(g.color));
      JsonValue nids = JsonValue::make_array();
      for (const auto& nid : g.node_ids) nids.array_val.push_back(JsonValue::make_string(nid));
      go.set("node_ids", std::move(nids));
      groups.array_val.push_back(std::move(go));
    }
    doc.set("groups", std::move(groups));
  }
  return doc;
}

bool parse_graph_json(const JsonValue& doc, WorkbenchGraph* out, std::string* error) {
  if (!doc.is_object() || !out) {
    if (error) *error = "graph document must be a JSON object";
    return false;
  }
  const auto* schema = doc.find("schema");
  if (!schema || !schema->is_string() || schema->str_val != kGraphSchema) {
    if (error) *error = std::string("graph schema must be '") + kGraphSchema + "'";
    return false;
  }
  const auto* mode_v = doc.find("mode");
  if (!mode_v || !mode_v->is_string()) {
    if (error) *error = "graph mode is required";
    return false;
  }
  auto mode = mode_from_string(mode_v->str_val);
  if (!mode.has_value()) {
    if (error) *error = "unknown graph mode '" + mode_v->str_val + "'";
    return false;
  }
  WorkbenchGraph g;
  g.mode = *mode;
  if (const auto* name = doc.find("name"); name && name->is_string()) g.name = name->str_val;

  const auto* nodes_v = doc.find("nodes");
  if (!nodes_v || !nodes_v->is_array()) {
    if (error) *error = "graph nodes must be an array";
    return false;
  }
  for (const auto& nv : nodes_v->array_val) {
    if (!nv.is_object()) continue;
    GraphNode n;
    if (const auto* v = nv.find("id"); v && v->is_string()) n.id = v->str_val;
    if (const auto* v = nv.find("component_id"); v && v->is_string()) n.component_id = v->str_val;
    if (const auto* v = nv.find("label"); v && v->is_string()) n.label = v->str_val;
    if (const auto* v = nv.find("x"); v && v->is_number()) n.x = v->as_number();
    if (const auto* v = nv.find("y"); v && v->is_number()) n.y = v->as_number();
    if (const auto* pv = nv.find("params"); pv && pv->is_object()) {
      for (const auto& kv : pv->object_val) n.params[kv.first] = kv.second;
    }
    g.nodes.push_back(std::move(n));
  }

  if (const auto* edges_v = doc.find("edges"); edges_v && edges_v->is_array()) {
    for (const auto& ev : edges_v->array_val) {
      if (!ev.is_object()) continue;
      GraphEdge e;
      if (const auto* v = ev.find("id"); v && v->is_string()) e.id = v->str_val;
      if (const auto* v = ev.find("from_node"); v && v->is_string()) e.from_node = v->str_val;
      if (const auto* v = ev.find("from_port"); v && v->is_string()) e.from_port = v->str_val;
      if (const auto* v = ev.find("to_node"); v && v->is_string()) e.to_node = v->str_val;
      if (const auto* v = ev.find("to_port"); v && v->is_string()) e.to_port = v->str_val;
      if (const auto* v = ev.find("role"); v && v->is_string()) e.role = v->str_val;
      g.edges.push_back(std::move(e));
    }
  }

  if (const auto* groups_v = doc.find("groups"); groups_v && groups_v->is_array()) {
    for (const auto& gv : groups_v->array_val) {
      if (!gv.is_object()) continue;
      GraphGroup grp;
      if (const auto* v = gv.find("id"); v && v->is_string()) grp.id = v->str_val;
      if (const auto* v = gv.find("label"); v && v->is_string()) grp.label = v->str_val;
      if (const auto* v = gv.find("collapsed"); v && v->is_bool()) grp.collapsed = v->bool_val;
      if (const auto* v = gv.find("color"); v && v->is_string()) grp.color = v->str_val;
      if (const auto* nids = gv.find("node_ids"); nids && nids->is_array()) {
        for (const auto& nv : nids->array_val) {
          if (nv.is_string()) grp.node_ids.push_back(nv.str_val);
        }
      }
      g.groups.push_back(std::move(grp));
    }
  }

  *out = std::move(g);
  return true;
}

bool load_graph_text(const std::string& text, WorkbenchGraph* out, std::string* error) {
  JsonValue root;
  if (!parse_json(text, &root, error)) return false;
  return parse_graph_json(root, out, error);
}

}  // namespace rp::dashboard::workbench
