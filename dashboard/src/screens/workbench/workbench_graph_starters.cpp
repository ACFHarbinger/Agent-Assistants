#include "screens/workbench/workbench_graph.hpp"

#include <algorithm>
#include <queue>
#include <set>

#include "workbench_graph_detail.hpp"

namespace rp::dashboard::workbench {

ExportResult export_l2_config(const WorkbenchGraph& graph, const ComponentCatalog& catalog,
                              const ExportOptions& opts) {
  ExportResult res;
  res.issues = validate_graph(graph, catalog);
  if (has_errors(res.issues)) {
    res.ok = false;
    return res;
  }

  const std::string run_name =
      !opts.run_name.empty() ? opts.run_name : (!graph.name.empty() ? graph.name : "workbench_run");
  auto order = topological_order(graph);

  JsonValue cfg = JsonValue::make_object();
  cfg.set("schema", JsonValue::make_string(kRunExportSchema));
  cfg.set("mode", JsonValue::make_string(mode_to_string(graph.mode)));
  cfg.set("run_name", JsonValue::make_string(run_name));
  cfg.set("seed", JsonValue::make_int(opts.seed));
  if (!catalog.name.empty()) cfg.set("catalog", JsonValue::make_string(catalog.name));

  auto node_obj = [&](const GraphNode& n, const ComponentSpec& spec) {
    JsonValue o = JsonValue::make_object();
    o.set("id", JsonValue::make_string(n.id));
    o.set("component_id", JsonValue::make_string(spec.id));
    o.set("kind", JsonValue::make_string(kind_to_string(spec.kind)));
    o.set("factory", JsonValue::make_string(spec.factory));
    o.set("params", params_map_to_json(n.params));
    return o;
  };

  if (graph.mode == WorkbenchMode::MlModel) {
    JsonValue trainer = JsonValue::make_object();
    trainer.set("max_steps", JsonValue::make_int(opts.max_steps));
    trainer.set("eval_every", JsonValue::make_int(opts.eval_every));
    trainer.set("log_every", JsonValue::make_int(opts.log_every));
    trainer.set("clip_grad_norm", JsonValue::make_double(opts.clip_grad_norm));
    cfg.set("trainer", std::move(trainer));

    JsonValue nodes = JsonValue::make_array();
    for (const auto& nid : order) {
      const GraphNode* n = graph.find_node(nid);
      const ComponentSpec* spec = n ? catalog.find(n->component_id) : nullptr;
      if (n && spec) nodes.array_val.push_back(node_obj(*n, *spec));
    }
    cfg.set("nodes", std::move(nodes));

    JsonValue edges = JsonValue::make_array();
    for (const auto& e : graph.edges) {
      JsonValue eo = JsonValue::make_object();
      eo.set("from_node", JsonValue::make_string(e.from_node));
      eo.set("from_port", JsonValue::make_string(e.from_port));
      eo.set("to_node", JsonValue::make_string(e.to_node));
      eo.set("to_port", JsonValue::make_string(e.to_port));
      edges.array_val.push_back(std::move(eo));
    }
    cfg.set("edges", std::move(edges));
  } else {
    cfg.set("time_limit_s", JsonValue::make_double(opts.time_limit_s));

    JsonValue root_node = JsonValue::make_null();
    JsonValue cuts = JsonValue::make_array();
    JsonValue operators = JsonValue::make_array();
    JsonValue optimizers = JsonValue::make_array();
    JsonValue sub_solvers = JsonValue::make_array();
    bool have_root = false;

    for (const auto& nid : order) {
      const GraphNode* n = graph.find_node(nid);
      const ComponentSpec* spec = n ? catalog.find(n->component_id) : nullptr;
      if (!n || !spec) continue;
      if (!have_root &&
          (spec->kind == ComponentKind::Solver || spec->kind == ComponentKind::Optimizer)) {
        root_node = node_obj(*n, *spec);
        have_root = true;
        continue;
      }
      switch (spec->kind) {
        case ComponentKind::Cut: cuts.array_val.push_back(node_obj(*n, *spec)); break;
        case ComponentKind::Operator: operators.array_val.push_back(node_obj(*n, *spec)); break;
        case ComponentKind::Optimizer: optimizers.array_val.push_back(node_obj(*n, *spec)); break;
        case ComponentKind::Solver: sub_solvers.array_val.push_back(node_obj(*n, *spec)); break;
        default: break;
      }
    }
    cfg.set("root", std::move(root_node));
    cfg.set("cuts", std::move(cuts));
    cfg.set("operators", std::move(operators));
    cfg.set("optimizers", std::move(optimizers));
    cfg.set("sub_solvers", std::move(sub_solvers));

    JsonValue links = JsonValue::make_array();
    for (const auto& e : graph.edges) {
      JsonValue lo = JsonValue::make_object();
      lo.set("from_node", JsonValue::make_string(e.from_node));
      lo.set("to_node", JsonValue::make_string(e.to_node));
      lo.set("role", JsonValue::make_string(e.role));
      links.array_val.push_back(std::move(lo));
    }
    cfg.set("links", std::move(links));
  }

  if (!graph.groups.empty()) {
    JsonValue groups = JsonValue::make_array();
    for (const auto& g : graph.groups) {
      JsonValue go = JsonValue::make_object();
      go.set("id", JsonValue::make_string(g.id));
      go.set("label", JsonValue::make_string(g.label));
      JsonValue nids = JsonValue::make_array();
      for (const auto& nid : g.node_ids) nids.array_val.push_back(JsonValue::make_string(nid));
      go.set("node_ids", std::move(nids));
      groups.array_val.push_back(std::move(go));
    }
    cfg.set("groups", std::move(groups));
  }

  res.ok = true;
  res.json_text = dump_json(cfg, 2);
  res.config = std::move(cfg);
  return res;
}

ExportResult build_l2_launch_payload(const WorkbenchGraph& graph, const ComponentCatalog& catalog,
                                     const ExportOptions& opts, bool dry_run, bool gpu) {
  ExportResult exp = export_l2_config(graph, catalog, opts);
  if (!exp.ok) return exp;
  JsonValue body = JsonValue::make_object();
  body.set("spec", exp.config);
  body.set("dry_run", JsonValue::make_bool(dry_run));
  body.set("gpu", JsonValue::make_bool(gpu));
  exp.config = std::move(body);
  exp.json_text = dump_json(exp.config, 2);
  return exp;
}

std::map<std::string, NodeRunState> derive_node_statuses(
    const WorkbenchGraph& graph, const std::string& run_status,
    const std::vector<std::string>& log_lines) {
  std::map<std::string, NodeRunState> out;
  const NodeRunState base = node_run_state_from_run_status(run_status);
  for (const auto& n : graph.nodes) out[n.id] = base;

  // Parse explicit per-node status markers in log lines: "[node:<id>] <state>"
  for (const auto& line : log_lines) {
    const std::size_t pos = line.find("[node:");
    if (pos == std::string::npos) continue;
    const std::size_t close = line.find(']', pos + 6);
    if (close == std::string::npos) continue;
    const std::string nid = line.substr(pos + 6, close - (pos + 6));
    if (!out.count(nid)) continue;
    std::string rest = line.substr(close + 1);
    while (!rest.empty() && (rest.front() == ' ' || rest.front() == ':' || rest.front() == '\t')) {
      rest.erase(rest.begin());
    }
    const std::size_t sp = rest.find_first_of(" \t\r\n");
    const std::string tok = (sp == std::string::npos) ? rest : rest.substr(0, sp);
    const NodeRunState parsed = node_run_state_from_run_status(tok);
    if (parsed != NodeRunState::Idle || tok == "idle") {
      out[nid] = parsed;
    }
  }
  return out;
}

WorkbenchGraph make_ml_starter_graph(const ComponentCatalog& catalog) {
  WorkbenchGraph g;
  g.mode = WorkbenchMode::MlModel;
  g.name = "mlp_classifier_starter";
  const auto* backbone = catalog.find("mlp_backbone");
  const auto* norm = catalog.find("layer_norm");
  const auto* act = catalog.find("activation");
  const auto* head = catalog.find("classifier_head");
  if (backbone && norm && act && head) {
    g.nodes.push_back(make_node_from_spec(*backbone, "n1"));
    g.nodes.push_back(make_node_from_spec(*norm, "n2"));
    g.nodes.push_back(make_node_from_spec(*act, "n3"));
    g.nodes.push_back(make_node_from_spec(*head, "n4"));
    g.edges.push_back({"e1", "n1", "emb", "n2", "x", ""});
    g.edges.push_back({"e2", "n2", "y", "n3", "x", ""});
    g.edges.push_back({"e3", "n3", "y", "n4", "features", ""});
    auto_layout(g);
  }
  return g;
}

WorkbenchGraph make_solver_starter_graph(const ComponentCatalog& catalog) {
  WorkbenchGraph g;
  g.mode = WorkbenchMode::Solver;
  g.name = "alns_routing_starter";
  const auto* alns = catalog.find("alns_solver");
  const auto* shaw = catalog.find("shaw_destroy");
  const auto* regret = catalog.find("regret_repair");
  const auto* sa = catalog.find("sa_optimizer");
  if (alns && shaw && regret && sa) {
    g.nodes.push_back(make_node_from_spec(*alns, "n1"));
    g.nodes.push_back(make_node_from_spec(*shaw, "n2"));
    g.nodes.push_back(make_node_from_spec(*regret, "n3"));
    g.nodes.push_back(make_node_from_spec(*sa, "n4"));
    g.edges.push_back({"e1", "n1", "", "n2", "", "uses_operator"});
    g.edges.push_back({"e2", "n1", "", "n3", "", "uses_operator"});
    g.edges.push_back({"e3", "n1", "", "n4", "", "uses_optimizer"});
    auto_layout(g);
  }
  return g;
}

}  // namespace rp::dashboard::workbench
