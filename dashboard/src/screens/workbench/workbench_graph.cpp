#include "screens/workbench/workbench_graph.hpp"

#include <algorithm>
#include <queue>
#include <set>

#include "workbench_graph_detail.hpp"

namespace rp::dashboard::workbench {

const GraphNode* WorkbenchGraph::find_node(const std::string& id) const {
  for (const auto& n : nodes) {
    if (n.id == id) return &n;
  }
  return nullptr;
}

GraphNode* WorkbenchGraph::find_node_mut(const std::string& id) {
  for (auto& n : nodes) {
    if (n.id == id) return &n;
  }
  return nullptr;
}

const GraphEdge* WorkbenchGraph::find_edge(const std::string& id) const {
  for (const auto& e : edges) {
    if (e.id == id) return &e;
  }
  return nullptr;
}

const GraphGroup* WorkbenchGraph::find_group(const std::string& id) const {
  for (const auto& g : groups) {
    if (g.id == id) return &g;
  }
  return nullptr;
}

GraphGroup* WorkbenchGraph::find_group_mut(const std::string& id) {
  for (auto& g : groups) {
    if (g.id == id) return &g;
  }
  return nullptr;
}

std::string WorkbenchGraph::next_node_id() const {
  for (std::int64_t i = 1; i < 100000; ++i) {
    const std::string cand = "n" + format_int_c(i);
    if (!find_node(cand)) return cand;
  }
  return "n_overflow";
}

std::string WorkbenchGraph::next_edge_id() const {
  for (std::int64_t i = 1; i < 100000; ++i) {
    const std::string cand = "e" + format_int_c(i);
    if (!find_edge(cand)) return cand;
  }
  return "e_overflow";
}

std::string WorkbenchGraph::next_group_id() const {
  for (std::int64_t i = 1; i < 100000; ++i) {
    const std::string cand = "g" + format_int_c(i);
    if (!find_group(cand)) return cand;
  }
  return "g_overflow";
}

void WorkbenchHistory::clear() {
  undo_stack_.clear();
  redo_stack_.clear();
}

void WorkbenchHistory::push(const WorkbenchGraph& snapshot, std::string description) {
  undo_stack_.push_back({snapshot, std::move(description)});
  if (undo_stack_.size() > max_depth_) {
    undo_stack_.erase(undo_stack_.begin());
  }
  redo_stack_.clear();
}

std::string WorkbenchHistory::undo_label() const {
  return undo_stack_.empty() ? "" : undo_stack_.back().label;
}

std::string WorkbenchHistory::redo_label() const {
  return redo_stack_.empty() ? "" : redo_stack_.back().label;
}

bool WorkbenchHistory::undo(WorkbenchGraph* current) {
  if (!current || undo_stack_.empty()) return false;
  Entry prev = std::move(undo_stack_.back());
  undo_stack_.pop_back();
  redo_stack_.push_back({*current, prev.label});
  *current = std::move(prev.graph);
  return true;
}

bool WorkbenchHistory::redo(WorkbenchGraph* current) {
  if (!current || redo_stack_.empty()) return false;
  Entry next = std::move(redo_stack_.back());
  redo_stack_.pop_back();
  undo_stack_.push_back({*current, next.label});
  *current = std::move(next.graph);
  return true;
}

std::string mode_to_string(WorkbenchMode mode) {
  return mode == WorkbenchMode::MlModel ? "ml_model" : "solver";
}

std::optional<WorkbenchMode> mode_from_string(const std::string& s) {
  if (s == "ml_model") return WorkbenchMode::MlModel;
  if (s == "solver") return WorkbenchMode::Solver;
  return std::nullopt;
}

std::string node_run_state_to_string(NodeRunState state) {
  switch (state) {
    case NodeRunState::Idle: return "idle";
    case NodeRunState::Queued: return "queued";
    case NodeRunState::Running: return "running";
    case NodeRunState::Done: return "done";
    case NodeRunState::Failed: return "failed";
    case NodeRunState::Cancelled: return "cancelled";
  }
  return "idle";
}

NodeRunState node_run_state_from_run_status(const std::string& run_status) {
  if (run_status == "queued" || run_status == "waiting_gpu") return NodeRunState::Queued;
  if (run_status == "running" || run_status == "stopping") return NodeRunState::Running;
  if (run_status == "done" || run_status == "ok" || run_status == "completed" ||
      run_status == "succeeded") {
    return NodeRunState::Done;
  }
  if (run_status == "failed" || run_status == "error") return NodeRunState::Failed;
  if (run_status == "cancelled" || run_status == "canceled") return NodeRunState::Cancelled;
  return NodeRunState::Idle;
}

std::string default_solver_role(ComponentKind target_kind) {
  switch (target_kind) {
    case ComponentKind::Cut: return "uses_cut";
    case ComponentKind::Operator: return "uses_operator";
    case ComponentKind::Optimizer: return "uses_optimizer";
    case ComponentKind::Solver: return "sub_solver";
    default: return "";
  }
}

GraphNode make_node_from_spec(const ComponentSpec& spec, std::string instance_id, double x,
                              double y) {
  GraphNode n;
  n.id = std::move(instance_id);
  n.component_id = spec.id;
  n.label = spec.name;
  n.x = x;
  n.y = y;
  for (const auto& p : spec.params) {
    if (p.default_value.has_value()) {
      n.params[p.name] = *p.default_value;
    } else if (p.type == ParamType::Int) {
      n.params[p.name] = JsonValue::make_int(
          p.low.has_value() ? static_cast<std::int64_t>(*p.low) : 0);
    } else if (p.type == ParamType::Float) {
      n.params[p.name] = JsonValue::make_double(p.low.value_or(0.0));
    } else if (p.type == ParamType::Bool) {
      n.params[p.name] = JsonValue::make_bool(false);
    } else if (p.type == ParamType::Str) {
      n.params[p.name] = JsonValue::make_string("");
    } else if (p.type == ParamType::Categorical && !p.choices.empty()) {
      n.params[p.name] = p.choices.front();
    }
  }
  return n;
}

std::string create_group(WorkbenchGraph& graph, const std::vector<std::string>& node_ids,
                         const std::string& label) {
  std::vector<std::string> valid;
  std::set<std::string> seen;
  for (const auto& id : node_ids) {
    if (graph.find_node(id) && seen.insert(id).second) {
      valid.push_back(id);
    }
  }
  if (valid.empty()) return "";

  // Remove selected nodes from any existing group so groups stay disjoint.
  for (auto& g : graph.groups) {
    g.node_ids.erase(
        std::remove_if(g.node_ids.begin(), g.node_ids.end(),
                       [&](const std::string& id) { return seen.count(id) > 0; }),
        g.node_ids.end());
  }
  prune_empty_groups(graph);

  GraphGroup grp;
  grp.id = graph.next_group_id();
  grp.label = label.empty() ? ("Sub-graph " + grp.id) : label;
  grp.node_ids = std::move(valid);
  const std::string gid = grp.id;
  graph.groups.push_back(std::move(grp));
  return gid;
}

bool ungroup(WorkbenchGraph& graph, const std::string& group_id) {
  const auto before = graph.groups.size();
  graph.groups.erase(
      std::remove_if(graph.groups.begin(), graph.groups.end(),
                     [&](const GraphGroup& g) { return g.id == group_id; }),
      graph.groups.end());
  return graph.groups.size() != before;
}

void prune_empty_groups(WorkbenchGraph& graph) {
  for (auto& g : graph.groups) {
    g.node_ids.erase(
        std::remove_if(g.node_ids.begin(), g.node_ids.end(),
                       [&](const std::string& id) { return graph.find_node(id) == nullptr; }),
        g.node_ids.end());
  }
  graph.groups.erase(
      std::remove_if(graph.groups.begin(), graph.groups.end(),
                     [](const GraphGroup& g) { return g.node_ids.empty(); }),
      graph.groups.end());
}

GraphClipboard copy_selection(const WorkbenchGraph& graph,
                              const std::vector<std::string>& node_ids) {
  GraphClipboard clip;
  clip.mode = graph.mode;
  std::set<std::string> selected;
  for (const auto& id : node_ids) {
    if (const auto* n = graph.find_node(id); n && selected.insert(id).second) {
      clip.nodes.push_back(*n);
    }
  }
  for (const auto& e : graph.edges) {
    if (selected.count(e.from_node) && selected.count(e.to_node)) {
      clip.edges.push_back(e);
    }
  }
  for (const auto& g : graph.groups) {
    bool all_in = !g.node_ids.empty();
    for (const auto& nid : g.node_ids) {
      if (!selected.count(nid)) {
        all_in = false;
        break;
      }
    }
    if (all_in) clip.groups.push_back(g);
  }
  return clip;
}

std::vector<std::string> paste_clipboard(WorkbenchGraph& graph, const GraphClipboard& clip,
                                         double dx, double dy) {
  std::vector<std::string> created;
  if (clip.empty() || clip.mode != graph.mode) return created;

  std::map<std::string, std::string> id_map;
  for (const auto& src : clip.nodes) {
    GraphNode copy = src;
    copy.id = graph.next_node_id();
    copy.x += dx;
    copy.y += dy;
    id_map[src.id] = copy.id;
    created.push_back(copy.id);
    graph.nodes.push_back(std::move(copy));
  }
  for (const auto& e : clip.edges) {
    auto fi = id_map.find(e.from_node);
    auto ti = id_map.find(e.to_node);
    if (fi == id_map.end() || ti == id_map.end()) continue;
    GraphEdge copy = e;
    copy.id = graph.next_edge_id();
    copy.from_node = fi->second;
    copy.to_node = ti->second;
    graph.edges.push_back(std::move(copy));
  }
  for (const auto& g : clip.groups) {
    std::vector<std::string> remapped;
    for (const auto& nid : g.node_ids) {
      if (auto it = id_map.find(nid); it != id_map.end()) remapped.push_back(it->second);
    }
    if (!remapped.empty()) {
      create_group(graph, remapped, g.label + " (copy)");
    }
  }
  return created;
}

bool ports_compatible(const PortSpec& out_port, const PortSpec& in_port, std::string* reason) {
  if (out_port.direction != PortDirection::Out || in_port.direction != PortDirection::In) {
    if (reason) *reason = "edge must connect an 'out' port to an 'in' port";
    return false;
  }
  const bool dtype_ok = (out_port.dtype == in_port.dtype) || out_port.dtype == "any" ||
                        out_port.dtype == "*" || in_port.dtype == "any" || in_port.dtype == "*";
  if (!dtype_ok) {
    if (reason) {
      *reason = "dtype mismatch: '" + out_port.dtype + "' -> '" + in_port.dtype + "'";
    }
    return false;
  }
  if (out_port.has_shape && in_port.has_shape) {
    if (out_port.shape.size() != in_port.shape.size()) {
      if (reason) {
        *reason = "shape rank mismatch: " + format_shape(out_port) + " -> " + format_shape(in_port);
      }
      return false;
    }
    for (std::size_t i = 0; i < out_port.shape.size(); ++i) {
      if (out_port.shape[i].has_value() && in_port.shape[i].has_value() &&
          *out_port.shape[i] != *in_port.shape[i]) {
        if (reason) {
          *reason = "shape dim[" + format_int_c(static_cast<std::int64_t>(i)) + "] mismatch: " +
                    format_shape(out_port) + " -> " + format_shape(in_port);
        }
        return false;
      }
    }
  }
  return true;
}

std::vector<std::string> topological_order(const WorkbenchGraph& graph) {
  std::map<std::string, int> indegree;
  std::map<std::string, std::vector<std::string>> adj;
  for (const auto& n : graph.nodes) indegree[n.id] = 0;
  for (const auto& e : graph.edges) {
    if (!indegree.count(e.from_node) || !indegree.count(e.to_node)) continue;
    adj[e.from_node].push_back(e.to_node);
    indegree[e.to_node]++;
  }
  std::queue<std::string> q;
  for (const auto& n : graph.nodes) {
    if (indegree[n.id] == 0) q.push(n.id);
  }
  std::vector<std::string> order;
  order.reserve(graph.nodes.size());
  while (!q.empty()) {
    std::string u = q.front();
    q.pop();
    order.push_back(u);
    for (const auto& v : adj[u]) {
      if (--indegree[v] == 0) q.push(v);
    }
  }
  if (order.size() != graph.nodes.size()) return {};
  return order;
}

}  // namespace rp::dashboard::workbench
