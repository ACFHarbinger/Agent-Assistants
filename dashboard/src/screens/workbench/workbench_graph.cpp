#include "screens/workbench/workbench_graph.hpp"
#include "screens/workbench/workbench_prompt_compare.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <queue>
#include <set>
#include <sstream>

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

namespace {

std::string ascii_lower_str(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  for (unsigned char c : s) {
    out.push_back(static_cast<char>(std::tolower(c)));
  }
  return out;
}

std::string collapse_ws_trim(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  bool in_ws = true;
  for (unsigned char c : s) {
    if (std::isspace(c)) {
      if (!in_ws && !out.empty()) out.push_back(' ');
      in_ws = true;
    } else {
      out.push_back(static_cast<char>(c));
      in_ws = false;
    }
  }
  while (!out.empty() && out.back() == ' ') out.pop_back();
  return out;
}

std::vector<std::string> split_ws_tokens(std::string_view s) {
  std::vector<std::string> tokens;
  std::string cur;
  for (unsigned char c : s) {
    if (std::isspace(c) || c == ',') {
      if (!cur.empty()) {
        tokens.push_back(std::move(cur));
        cur.clear();
      }
    } else {
      cur.push_back(static_cast<char>(c));
    }
  }
  if (!cur.empty()) tokens.push_back(std::move(cur));
  return tokens;
}

std::string json_string_or_joined(const JsonValue* v) {
  if (!v) return {};
  if (v->is_string()) return v->str_val;
  if (v->is_array()) {
    std::string out;
    for (const auto& item : v->array_val) {
      if (!item.is_string() || item.str_val.empty()) continue;
      if (!out.empty()) out += "; ";
      out += item.str_val;
    }
    return out;
  }
  if (v->is_int()) return format_int_c(v->int_val);
  if (v->is_double()) return format_double_c(v->double_val);
  return {};
}

bool read_file_text(const std::filesystem::path& path, std::string* out) {
  std::ifstream in(path, std::ios::in | std::ios::binary);
  if (!in.is_open()) return false;
  std::ostringstream ss;
  ss << in.rdbuf();
  *out = ss.str();
  return true;
}

std::string trace_comfy_prompt_node(const JsonValue& doc, const std::string& node_id,
                                    bool want_positive, int depth = 0) {
  if (depth > 8 || node_id.empty()) return {};
  const JsonValue* node = doc.find(node_id);
  if (!node || !node->is_object()) return {};
  const JsonValue* inputs = node->find("inputs");
  if (!inputs || !inputs->is_object()) return {};
  const JsonValue* cls = node->find("class_type");
  const std::string class_type = cls && cls->is_string() ? cls->str_val : "";

  if (const JsonValue* txt = inputs->find("text"); txt && txt->is_string()) {
    return txt->str_val;
  }

  const char* primary_key = want_positive ? "positive" : "negative";
  for (const char* key : {primary_key, "conditioning", "cond"}) {
    const JsonValue* link = inputs->find(key);
    if (link && link->is_array() && !link->array_val.empty() && link->array_val[0].is_string()) {
      const std::string traced =
          trace_comfy_prompt_node(doc, link->array_val[0].str_val, want_positive, depth + 1);
      if (!traced.empty()) return traced;
    }
  }
  if (class_type.find("CLIPTextEncode") != std::string::npos) {
    if (const JsonValue* txt = inputs->find("text_g"); txt && txt->is_string()) return txt->str_val;
  }
  return {};
}

void enrich_run_from_workflow_json(const std::filesystem::path& wf_path, PastPromptRun* run) {
  if (!run) return;
  std::error_code ec;
  if (!std::filesystem::is_regular_file(wf_path, ec)) return;
  std::string raw;
  if (!read_file_text(wf_path, &raw)) return;
  JsonValue doc;
  if (!parse_json(raw, &doc) || !doc.is_object()) return;

  std::string pos_ref;
  std::string neg_ref;
  std::vector<std::string> clip_texts;

  for (const auto& [nid, node] : doc.object_val) {
    (void)nid;
    if (!node.is_object()) continue;
    const JsonValue* cls = node.find("class_type");
    const JsonValue* inputs = node.find("inputs");
    if (!cls || !cls->is_string() || !inputs || !inputs->is_object()) continue;
    const std::string& class_type = cls->str_val;

    if (class_type.find("CLIPTextEncode") != std::string::npos) {
      if (const JsonValue* txt = inputs->find("text"); txt && txt->is_string()) {
        clip_texts.push_back(txt->str_val);
      }
    }

    const bool is_sampler = class_type.find("Sampler") != std::string::npos;
    if (is_sampler) {
      if (run->sampler.empty()) {
        if (const JsonValue* s = inputs->find("sampler_name"); s && s->is_string()) {
          run->sampler = s->str_val;
        }
      }
      if (run->steps == 0) {
        if (const JsonValue* st = inputs->find("steps"); st && st->is_number()) {
          run->steps = static_cast<int>(st->as_number(0.0));
        }
      }
      if (run->cfg == 0.0) {
        if (const JsonValue* c = inputs->find("cfg"); c && c->is_number()) {
          run->cfg = c->as_number(0.0);
        }
      }
      if (run->scheduler.empty()) {
        if (const JsonValue* sch = inputs->find("scheduler"); sch && sch->is_string()) {
          run->scheduler = sch->str_val;
        }
      }
      if (run->seed.empty()) {
        if (const JsonValue* sd = inputs->find("seed"); sd && sd->is_number()) {
          run->seed = format_int_c(static_cast<std::int64_t>(sd->as_number(0.0)));
        }
      }
      if (const JsonValue* p = inputs->find("positive");
          p && p->is_array() && !p->array_val.empty() && p->array_val[0].is_string()) {
        pos_ref = p->array_val[0].str_val;
      }
      if (const JsonValue* n = inputs->find("negative");
          n && n->is_array() && !n->array_val.empty() && n->array_val[0].is_string()) {
        neg_ref = n->array_val[0].str_val;
      }
    }
  }

  if (run->positive_prompt.empty() && !pos_ref.empty()) {
    run->positive_prompt = trace_comfy_prompt_node(doc, pos_ref, true);
  }
  if (run->negative_prompt.empty() && !neg_ref.empty()) {
    run->negative_prompt = trace_comfy_prompt_node(doc, neg_ref, false);
  }
  if (run->positive_prompt.empty() && !clip_texts.empty()) {
    run->positive_prompt = clip_texts[0];
  }
  if (run->negative_prompt.empty() && clip_texts.size() >= 2) {
    run->negative_prompt = clip_texts[1];
  }
}

std::string resolve_thumbnail_path(const PastPromptRun& run,
                                   const std::filesystem::path& experiments_dir,
                                   const std::vector<std::string>& image_search_roots) {
  std::error_code ec;
  auto is_existing_file = [&](const std::filesystem::path& p) -> std::string {
    if (!p.empty() && std::filesystem::is_regular_file(p, ec)) return p.lexically_normal().string();
    return {};
  };

  if (!run.thumbnail_path.empty()) {
    if (auto found = is_existing_file(run.thumbnail_path); !found.empty()) return found;
    if (!experiments_dir.empty()) {
      if (auto found = is_existing_file(experiments_dir / run.thumbnail_path); !found.empty()) {
        return found;
      }
    }
    for (const auto& root : image_search_roots) {
      if (auto found = is_existing_file(std::filesystem::path(root) / run.thumbnail_path);
          !found.empty()) {
        return found;
      }
    }
  }

  std::vector<std::filesystem::path> candidate_dirs;
  if (!experiments_dir.empty()) {
    candidate_dirs.push_back(experiments_dir);
    if (!run.workflow_path.empty()) {
      const auto wf_parent = (experiments_dir / run.workflow_path).parent_path();
      if (!wf_parent.empty()) candidate_dirs.push_back(wf_parent);
    }
  }
  for (const auto& root : image_search_roots) {
    if (root.empty()) continue;
    const std::filesystem::path rp(root);
    if (!std::filesystem::is_directory(rp, ec)) continue;
    candidate_dirs.push_back(rp);
    // Bounded depth-2 scan for scratch/output folders (e.g. agent-scratch/qg_setup/*).
    int scanned = 0;
    for (const auto& e1 : std::filesystem::directory_iterator(rp, ec)) {
      if (scanned++ > 200) break;
      if (!e1.is_directory(ec)) continue;
      candidate_dirs.push_back(e1.path());
      for (const auto& e2 : std::filesystem::directory_iterator(e1.path(), ec)) {
        if (scanned++ > 200) break;
        if (e2.is_directory(ec)) candidate_dirs.push_back(e2.path());
      }
    }
  }

  for (const auto& name : run.outputs) {
    if (name.empty()) continue;
    const std::filesystem::path out_p(name);
    if (out_p.is_absolute()) {
      if (auto found = is_existing_file(out_p); !found.empty()) return found;
      continue;
    }
    for (const auto& dir : candidate_dirs) {
      if (auto found = is_existing_file(dir / out_p); !found.empty()) return found;
    }
  }
  return {};
}

}  // namespace

PromptStats analyze_prompt(std::string_view text) {
  PromptStats stats;
  stats.char_count = text.size();
  for (char c : text) {
    if (c == ',') ++stats.comma_count;
  }
  stats.clause_count = tokenize_prompt_clauses(text).size();
  stats.token_count = split_ws_tokens(text).size();
  return stats;
}

std::vector<std::string> tokenize_prompt_clauses(std::string_view text) {
  std::vector<std::string> clauses;
  std::size_t start = 0;
  while (start <= text.size()) {
    const std::size_t comma = text.find(',', start);
    const std::size_t end = (comma == std::string_view::npos) ? text.size() : comma;
    std::string cleaned = collapse_ws_trim(text.substr(start, end - start));
    if (!cleaned.empty()) clauses.push_back(std::move(cleaned));
    if (comma == std::string_view::npos) break;
    start = comma + 1;
  }
  return clauses;
}

PromptTokenDiff diff_prompt_tokens(std::string_view past_text, std::string_view manual_text) {
  PromptTokenDiff diff;
  const bool use_clauses =
      (past_text.find(',') != std::string_view::npos) ||
      (manual_text.find(',') != std::string_view::npos);
  const std::vector<std::string> a =
      use_clauses ? tokenize_prompt_clauses(past_text) : split_ws_tokens(past_text);
  const std::vector<std::string> b =
      use_clauses ? tokenize_prompt_clauses(manual_text) : split_ws_tokens(manual_text);

  std::vector<std::string> a_norm;
  std::vector<std::string> b_norm;
  a_norm.reserve(a.size());
  b_norm.reserve(b.size());
  for (const auto& t : a) a_norm.push_back(ascii_lower_str(t));
  for (const auto& t : b) b_norm.push_back(ascii_lower_str(t));

  const std::size_t m = a.size();
  const std::size_t n = b.size();
  if (m == 0 && n == 0) return diff;

  // Guard LCS DP size for pathological inputs; normal prompts are <= 250 tokens.
  if (m <= 512 && n <= 512) {
    std::vector<int> dp((m + 1) * (n + 1), 0);
    auto at = [&](std::size_t i, std::size_t j) -> int& { return dp[i * (n + 1) + j]; };
    for (std::size_t i = m; i-- > 0;) {
      for (std::size_t j = n; j-- > 0;) {
        if (a_norm[i] == b_norm[j]) {
          at(i, j) = 1 + at(i + 1, j + 1);
        } else {
          at(i, j) = std::max(at(i + 1, j), at(i, j + 1));
        }
      }
    }
    std::size_t i = 0;
    std::size_t j = 0;
    while (i < m && j < n) {
      if (a_norm[i] == b_norm[j]) {
        diff.unchanged.push_back(b[j]);
        diff.ops.push_back({PromptDiffOp::Kind::Unchanged, b[j]});
        ++i;
        ++j;
      } else if (at(i + 1, j) >= at(i, j + 1)) {
        diff.removed.push_back(a[i]);
        diff.ops.push_back({PromptDiffOp::Kind::Removed, a[i]});
        ++i;
      } else {
        diff.added.push_back(b[j]);
        diff.ops.push_back({PromptDiffOp::Kind::Added, b[j]});
        ++j;
      }
    }
    while (i < m) {
      diff.removed.push_back(a[i]);
      diff.ops.push_back({PromptDiffOp::Kind::Removed, a[i]});
      ++i;
    }
    while (j < n) {
      diff.added.push_back(b[j]);
      diff.ops.push_back({PromptDiffOp::Kind::Added, b[j]});
      ++j;
    }
    return diff;
  }

  std::set<std::string> a_set(a_norm.begin(), a_norm.end());
  std::set<std::string> b_set(b_norm.begin(), b_norm.end());
  for (std::size_t i = 0; i < m; ++i) {
    if (!b_set.count(a_norm[i])) {
      diff.removed.push_back(a[i]);
      diff.ops.push_back({PromptDiffOp::Kind::Removed, a[i]});
    }
  }
  for (std::size_t j = 0; j < n; ++j) {
    if (a_set.count(b_norm[j])) {
      diff.unchanged.push_back(b[j]);
      diff.ops.push_back({PromptDiffOp::Kind::Unchanged, b[j]});
    } else {
      diff.added.push_back(b[j]);
      diff.ops.push_back({PromptDiffOp::Kind::Added, b[j]});
    }
  }
  return diff;
}

void ManualPromptCompareModel::set_positive_draft(std::string text) {
  positive_draft_ = std::move(text);
}

void ManualPromptCompareModel::set_negative_draft(std::string text) {
  negative_draft_ = std::move(text);
}

PromptStats ManualPromptCompareModel::positive_stats() const {
  return analyze_prompt(positive_draft_);
}

PromptStats ManualPromptCompareModel::negative_stats() const {
  return analyze_prompt(negative_draft_);
}

bool ManualPromptCompareModel::load_history_from_jsonl(
    const std::string& jsonl_text, const std::string& experiments_dir,
    const std::vector<std::string>& image_search_roots) {
  std::vector<PastPromptRun> parsed;
  std::istringstream stream(jsonl_text);
  std::string line;
  std::size_t idx = 0;
  const std::filesystem::path exp_dir(experiments_dir);

  while (std::getline(stream, line)) {
    const std::string trimmed = collapse_ws_trim(line);
    if (trimmed.empty()) continue;
    JsonValue obj;
    if (!parse_json(line, &obj) || !obj.is_object()) continue;

    PastPromptRun run;
    run.timestamp = json_string_or_joined(obj.find("timestamp"));
    if (run.timestamp.empty()) run.timestamp = json_string_or_joined(obj.find("ts"));
    run.workflow_path = json_string_or_joined(obj.find("workflow_path"));
    if (run.workflow_path.empty()) run.workflow_path = json_string_or_joined(obj.find("workflow"));
    run.parent_workflow = json_string_or_joined(obj.find("parent_workflow"));
    if (run.parent_workflow.empty()) run.parent_workflow = json_string_or_joined(obj.find("parent"));
    run.backbone = json_string_or_joined(obj.find("backbone"));
    run.changes = json_string_or_joined(obj.find("changes"));
    run.verdict = json_string_or_joined(obj.find("verdict"));
    run.wins = json_string_or_joined(obj.find("wins"));
    run.gaps = json_string_or_joined(obj.find("gaps"));

    run.positive_prompt = json_string_or_joined(obj.find("positive_prompt"));
    if (run.positive_prompt.empty()) run.positive_prompt = json_string_or_joined(obj.find("prompt"));
    run.negative_prompt = json_string_or_joined(obj.find("negative_prompt"));
    run.sampler = json_string_or_joined(obj.find("sampler"));
    if (const JsonValue* st = obj.find("steps"); st && st->is_number()) {
      run.steps = static_cast<int>(st->as_number(0.0));
    }
    if (const JsonValue* cfg = obj.find("cfg"); cfg && cfg->is_number()) {
      run.cfg = cfg->as_number(0.0);
    }
    run.scheduler = json_string_or_joined(obj.find("scheduler"));
    run.seed = json_string_or_joined(obj.find("seed"));
    if (run.seed.empty()) {
      if (const JsonValue* seeds = obj.find("seeds"); seeds && seeds->is_array()) {
        for (const auto& s : seeds->array_val) {
          if (!s.is_number()) continue;
          if (!run.seed.empty()) run.seed += ", ";
          run.seed += format_int_c(static_cast<std::int64_t>(s.as_number(0.0)));
        }
      }
    }

    if (const JsonValue* rt = obj.find("runtime_s_warm"); rt && rt->is_number()) {
      run.runtime_s = rt->as_number(0.0);
    } else if (const JsonValue* rt2 = obj.find("runtime_s"); rt2) {
      if (rt2->is_number()) {
        run.runtime_s = rt2->as_number(0.0);
      } else if (rt2->is_object() && !rt2->object_val.empty()) {
        double sum = 0.0;
        int cnt = 0;
        for (const auto& [k, v] : rt2->object_val) {
          (void)k;
          if (v.is_number()) {
            sum += v.as_number(0.0);
            ++cnt;
          }
        }
        if (cnt > 0) run.runtime_s = sum / static_cast<double>(cnt);
      }
    }

    for (const char* vkey : {"peak_vram_mib", "vram_mib", "vram"}) {
      if (const JsonValue* vr = obj.find(vkey); vr && vr->is_number()) {
        run.peak_vram_mib = static_cast<std::int64_t>(vr->as_number(0.0));
        break;
      }
    }

    if (const JsonValue* outs = obj.find("outputs"); outs && outs->is_array()) {
      for (const auto& item : outs->array_val) {
        if (item.is_string() && !item.str_val.empty()) run.outputs.push_back(item.str_val);
      }
    }
    run.thumbnail_path = json_string_or_joined(obj.find("thumbnail"));
    if (run.thumbnail_path.empty()) {
      run.thumbnail_path = json_string_or_joined(obj.find("image_path"));
    }

    if (!experiments_dir.empty() && !run.workflow_path.empty()) {
      const auto wf_path = (exp_dir / run.workflow_path).lexically_normal();
      enrich_run_from_workflow_json(wf_path, &run);
    }
    run.thumbnail_path = resolve_thumbnail_path(run, exp_dir, image_search_roots);

    run.id = !run.workflow_path.empty() ? (run.workflow_path + "#" + format_int_c(static_cast<std::int64_t>(idx)))
                                        : ("run#" + format_int_c(static_cast<std::int64_t>(idx)));
    ++idx;
    parsed.push_back(std::move(run));
  }

  std::reverse(parsed.begin(), parsed.end());
  set_past_runs(std::move(parsed));
  return !past_runs_.empty();
}

bool ManualPromptCompareModel::load_history_file(
    const std::string& log_jsonl_path, const std::vector<std::string>& image_search_roots,
    std::string* error) {
  const std::filesystem::path p(log_jsonl_path);
  std::string raw;
  if (!read_file_text(p, &raw)) {
    if (error) *error = "Cannot read history file: " + log_jsonl_path;
    return false;
  }
  const std::string exp_dir = p.parent_path().string();
  const bool any = load_history_from_jsonl(raw, exp_dir, image_search_roots);
  if (!any && error) *error = "No past runs found in " + log_jsonl_path;
  return any;
}

void ManualPromptCompareModel::set_past_runs(std::vector<PastPromptRun> runs) {
  past_runs_ = std::move(runs);
  selected_run_index_ = past_runs_.empty() ? -1 : 0;
}

std::vector<int> ManualPromptCompareModel::filter_run_indices(std::string_view query) const {
  const std::string q = ascii_lower_str(collapse_ws_trim(query));
  std::vector<int> matches;
  for (std::size_t i = 0; i < past_runs_.size(); ++i) {
    if (q.empty()) {
      matches.push_back(static_cast<int>(i));
      continue;
    }
    const auto& r = past_runs_[i];
    auto has = [&](std::string_view field) {
      return ascii_lower_str(field).find(q) != std::string::npos;
    };
    if (has(r.workflow_path) || has(r.backbone) || has(r.verdict) || has(r.changes) ||
        has(r.sampler) || has(r.positive_prompt) || has(r.timestamp)) {
      matches.push_back(static_cast<int>(i));
    }
  }
  return matches;
}

bool ManualPromptCompareModel::select_run(int index) {
  if (index < 0 || static_cast<std::size_t>(index) >= past_runs_.size()) return false;
  selected_run_index_ = index;
  return true;
}

const PastPromptRun* ManualPromptCompareModel::selected_run() const {
  if (selected_run_index_ < 0 ||
      static_cast<std::size_t>(selected_run_index_) >= past_runs_.size()) {
    return nullptr;
  }
  return &past_runs_[static_cast<std::size_t>(selected_run_index_)];
}

PromptTokenDiff ManualPromptCompareModel::diff_positive_against_selected() const {
  const PastPromptRun* run = selected_run();
  return diff_prompt_tokens(run ? std::string_view(run->positive_prompt) : std::string_view{},
                            positive_draft_);
}

PromptTokenDiff ManualPromptCompareModel::diff_negative_against_selected() const {
  const PastPromptRun* run = selected_run();
  return diff_prompt_tokens(run ? std::string_view(run->negative_prompt) : std::string_view{},
                            negative_draft_);
}

bool ManualPromptCompareModel::copy_selected_to_draft(bool include_positive,
                                                      bool include_negative) {
  const PastPromptRun* run = selected_run();
  if (!run) return false;
  if (include_positive) positive_draft_ = run->positive_prompt;
  if (include_negative) negative_draft_ = run->negative_prompt;
  return true;
}

}  // namespace rp::dashboard::workbench
