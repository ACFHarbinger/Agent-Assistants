#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "screens/workbench/workbench_graph.hpp"
#include "screens/workbench/workbench_json.hpp"
#include "screens/workbench/workbench_prompt_compare.hpp"
#include "screens/workbench/workbench_spec.hpp"

using namespace rp::dashboard::workbench;

namespace {

int g_checks = 0;

void check(bool cond, const char* msg) {
  ++g_checks;
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    std::exit(1);
  }
}

void test_json_roundtrip_and_locale_safety() {
  JsonValue obj = JsonValue::make_object();
  obj.set("int", JsonValue::make_int(42));
  obj.set("flt", JsonValue::make_double(3.25));
  obj.set("flag", JsonValue::make_bool(true));
  obj.set("nil", JsonValue::make_null());
  obj.set("text", JsonValue::make_string("hello \"world\"\nline2"));
  const std::string dumped = dump_json(obj, 2);
  check(dumped.find("3.25") != std::string::npos, "float uses dot decimal");

  JsonValue parsed;
  std::string err;
  check(parse_json(dumped, &parsed, &err), "parse_json succeeds");
  check(parsed.find("int")->int_val == 42, "int round-trip");
  check(parsed.find("flt")->as_number() == 3.25, "double round-trip");
  check(parsed.find("flag")->bool_val == true, "bool round-trip");
  check(parsed.find("nil")->is_null(), "null round-trip");
  check(parsed.find("text")->str_val == "hello \"world\"\nline2", "string escape round-trip");
}

void test_starter_catalog_passes_l0() {
  ComponentCatalog cat = make_starter_catalog();
  JsonValue j = catalog_to_json(cat);
  auto issues = validate_catalog_json(j);
  check(issues.empty(), "starter catalog has zero L0 issues");

  ComponentCatalog reloaded;
  std::vector<SpecIssue> reload_issues;
  check(load_catalog_text(dump_json(j, 2), &reloaded, &reload_issues), "catalog JSON round-trip");
  check(reload_issues.empty(), "reloaded catalog has zero L0 issues");
  check(reloaded.components.size() == cat.components.size(), "catalog component count preserved");
}

void test_l0_spec_rejections() {
  // 1. Solver declaring ports MUST fail L0.
  {
    const std::string bad_solver = R"({
      "schema": "rp-component@1",
      "id": "bad_solver",
      "kind": "solver",
      "name": "Bad Solver",
      "factory": "pipeline.src.optimization:BadSolver",
      "params": {},
      "ports": [{"name": "x", "direction": "in", "dtype": "float32"}]
    })";
    JsonValue doc;
    check(parse_json(bad_solver, &doc), "bad_solver JSON parses");
    auto issues = validate_component_json(doc);
    check(!issues.empty(), "solver with ports rejected by L0");
  }

  // 2. Layer missing an 'out' port MUST fail L0.
  {
    const std::string bad_layer = R"({
      "schema": "rp-component@1",
      "id": "bad_layer",
      "kind": "layer",
      "name": "Bad Layer",
      "factory": "pipeline.src.ml:BadLayer",
      "params": {},
      "ports": [{"name": "x", "direction": "in", "dtype": "float32"}]
    })";
    JsonValue doc;
    check(parse_json(bad_layer, &doc), "bad_layer JSON parses");
    auto issues = validate_component_json(doc);
    check(!issues.empty(), "layer without out port rejected by L0");
  }

  // 3. Shape dim 0 MUST fail L0 (must use null for free dim).
  {
    const std::string bad_shape = R"({
      "schema": "rp-component@1",
      "id": "bad_shape",
      "kind": "layer",
      "name": "Bad Shape",
      "factory": "pipeline.src.ml:BadShape",
      "params": {},
      "ports": [
        {"name": "x", "direction": "in", "dtype": "float32", "shape": [0, 64]},
        {"name": "y", "direction": "out", "dtype": "float32", "shape": [null, 64]}
      ]
    })";
    JsonValue doc;
    check(parse_json(bad_shape, &doc), "bad_shape JSON parses");
    auto issues = validate_component_json(doc);
    check(!issues.empty(), "shape dim 0 rejected by L0");
  }

  // 4. Param default out of bounds & bool default for int param rejected.
  {
    const std::string bad_param = R"({
      "schema": "rp-component@1",
      "id": "bad_param",
      "kind": "optimizer",
      "name": "Bad Param",
      "factory": "pipeline.src.optimization:BadOpt",
      "params": {
        "steps": {"type": "int", "low": 10, "high": 100, "default": true},
        "lr": {"type": "float", "low": 0.001, "high": 0.1, "default": 5.0}
      },
      "ports": []
    })";
    JsonValue doc;
    check(parse_json(bad_param, &doc), "bad_param JSON parses");
    auto issues = validate_component_json(doc);
    check(issues.size() >= 2, "invalid param defaults rejected by L0");
  }

  // 5. Duplicate catalog IDs rejected.
  {
    ComponentCatalog cat;
    cat.name = "dup";
    auto starter = make_starter_catalog();
    cat.components.push_back(starter.components[0]);
    cat.components.push_back(starter.components[0]);
    auto issues = validate_catalog_json(catalog_to_json(cat));
    check(!issues.empty(), "duplicate catalog component IDs rejected");
  }
}

void test_ml_model_mode_validation_and_export() {
  ComponentCatalog cat = make_starter_catalog();
  WorkbenchGraph g = make_ml_starter_graph(cat);
  auto issues = validate_graph(g, cat);
  check(!has_errors(issues), "ML starter graph has zero errors");

  // Round-trip save/load.
  std::string err;
  WorkbenchGraph loaded;
  check(load_graph_text(dump_json(graph_to_json(g), 2), &loaded, &err), "ML graph JSON round-trip");
  check(loaded.nodes.size() == g.nodes.size() && loaded.edges.size() == g.edges.size(),
        "ML graph node/edge count preserved");

  // Export L2 config.
  ExportOptions opts;
  opts.run_name = "test_mlp_run";
  opts.seed = 77;
  auto exp = export_l2_config(g, cat, opts);
  check(exp.ok, "ML L2 config export succeeds");
  check(exp.config.find("schema")->str_val == kRunExportSchema, "L2 schema matches");
  check(exp.config.find("mode")->str_val == "ml_model", "L2 mode is ml_model");
  check(exp.config.find("nodes")->array_val.size() == 4, "L2 nodes exported in topo order");
  check(exp.config.find("nodes")->array_val[0].find("id")->str_val == "n1", "topo first is n1");
  check(exp.config.find("nodes")->array_val[3].find("id")->str_val == "n4", "topo last is n4");

  // Shape rank mismatch: linear (2D) -> conv2d (4D) must fail!
  WorkbenchGraph bad_shape_g = g;
  bad_shape_g.nodes.push_back(make_node_from_spec(*cat.find("conv2d"), "n5"));
  bad_shape_g.edges.push_back({"e_bad", "n3", "y", "n5", "image", ""});
  auto shape_issues = validate_graph(bad_shape_g, cat);
  check(has_errors(shape_issues), "2D -> 4D port shape mismatch rejected");
  auto bad_exp = export_l2_config(bad_shape_g, cat, opts);
  check(!bad_exp.ok, "export refused when graph has errors");

  // Cycle detection: n4.logits -> n1.x must fail!
  WorkbenchGraph cyclic_g = g;
  cyclic_g.edges.push_back({"e_cyc", "n4", "logits", "n1", "x", ""});
  check(topological_order(cyclic_g).empty(), "cyclic graph has empty topological order");
  check(has_errors(validate_graph(cyclic_g, cat)), "cyclic graph rejected");

  // Out-of-bounds param value must fail!
  WorkbenchGraph bad_param_g = g;
  bad_param_g.find_node_mut("n1")->params["depth"] = JsonValue::make_int(999);
  check(has_errors(validate_graph(bad_param_g, cat)), "out-of-bounds param rejected");
}

void test_solver_mode_l0_rules_and_export() {
  ComponentCatalog cat = make_starter_catalog();
  WorkbenchGraph g = make_solver_starter_graph(cat);
  auto issues = validate_graph(g, cat);
  check(!has_errors(issues), "Solver starter graph has zero errors");

  // Export L2 config.
  ExportOptions opts;
  opts.run_name = "test_alns_run";
  opts.time_limit_s = 120.0;
  auto exp = export_l2_config(g, cat, opts);
  check(exp.ok, "Solver L2 config export succeeds");
  check(exp.config.find("mode")->str_val == "solver", "L2 mode is solver");
  check(exp.config.find("root")->find("component_id")->str_val == "alns_solver",
        "L2 solver root is alns_solver");
  check(exp.config.find("operators")->array_val.size() == 2, "2 operators exported");
  check(exp.config.find("optimizers")->array_val.size() == 1, "1 optimizer exported");

  // L0 rule: attaching a port edge to a solver/operator MUST fail!
  WorkbenchGraph port_edge_g = g;
  port_edge_g.edges[0].from_port = "out";
  port_edge_g.edges[0].to_port = "in";
  check(has_errors(validate_graph(port_edge_g, cat)),
        "port edge on solver/operator rejected as L0 spec error");

  // Role mismatch: uses_cut pointing to an operator MUST fail!
  WorkbenchGraph bad_role_g = g;
  bad_role_g.edges[0].role = "uses_cut";
  check(has_errors(validate_graph(bad_role_g, cat)), "solver link role mismatch rejected");

  // Cross-mode guard: placing a layer in Solver mode MUST fail!
  WorkbenchGraph mixed_g = g;
  mixed_g.nodes.push_back(make_node_from_spec(*cat.find("linear"), "n_ml"));
  check(has_errors(validate_graph(mixed_g, cat)), "layer node in Solver mode rejected");
}

void test_lane22_undo_redo_history() {
  ComponentCatalog cat = make_starter_catalog();
  WorkbenchGraph g = make_ml_starter_graph(cat);
  WorkbenchHistory history;
  check(!history.can_undo() && !history.can_redo(), "fresh history is empty");

  // Push snapshot before adding a node.
  history.push(g, "add conv2d");
  g.nodes.push_back(make_node_from_spec(*cat.find("conv2d"), "n5"));
  check(history.can_undo(), "can undo after push");
  check(!history.can_redo(), "cannot redo before undo");
  check(history.undo_label() == "add conv2d", "undo label matches");

  // Push second snapshot before param edit.
  history.push(g, "edit depth");
  g.find_node_mut("n1")->params["depth"] = JsonValue::make_int(4);
  check(g.nodes.size() == 5, "graph has 5 nodes");

  // Undo param edit.
  check(history.undo(&g), "first undo succeeds");
  check(g.find_node("n1")->params.at("depth").int_val != 4, "param edit undone");
  check(history.can_redo(), "can redo after undo");
  check(history.redo_label() == "edit depth", "redo label matches");

  // Undo add node.
  check(history.undo(&g), "second undo succeeds");
  check(g.nodes.size() == 4, "node addition undone");
  check(!history.can_undo(), "undo stack exhausted");

  // Redo add node.
  check(history.redo(&g), "redo succeeds");
  check(g.nodes.size() == 5, "node addition redone");

  // Pushing a new change clears redo branch.
  history.push(g, "branching edit");
  check(!history.can_redo(), "redo stack cleared after new push");
}

void test_lane22_copy_paste_and_groups() {
  ComponentCatalog cat = make_starter_catalog();
  WorkbenchGraph g = make_ml_starter_graph(cat);

  // Create a sub-graph group over n1 and n2.
  const std::string gid = create_group(g, {"n1", "n2"}, "Encoder Block");
  check(!gid.empty(), "create_group returns non-empty group id");
  check(g.groups.size() == 1, "group added to graph");
  check(g.find_group(gid)->label == "Encoder Block", "group label preserved");
  check(g.find_group(gid)->node_ids.size() == 2, "group contains 2 nodes");

  // Save / load round-trip preserves groups.
  WorkbenchGraph reloaded;
  std::string err;
  check(load_graph_text(dump_json(graph_to_json(g), 2), &reloaded, &err),
        "graph with group JSON round-trip");
  check(reloaded.groups.size() == 1, "reloaded graph keeps 1 group");
  check(reloaded.groups[0].label == "Encoder Block", "reloaded group label preserved");
  check(reloaded.groups[0].node_ids.size() == 2, "reloaded group members preserved");

  // L2 export preserves groups metadata while keeping Lane 7 schema intact.
  ExportOptions opts;
  opts.run_name = "grouped_run";
  auto exp = export_l2_config(g, cat, opts);
  check(exp.ok, "grouped graph exports L2 config cleanly");
  check(exp.config.find("groups") != nullptr && exp.config.find("groups")->array_val.size() == 1,
        "L2 export includes groups metadata");

  // Copy/paste selection {"n1", "n2"} copies both nodes, internal edge, and contained group.
  const GraphClipboard clip = copy_selection(g, {"n1", "n2"});
  check(!clip.empty(), "clipboard populated");
  check(clip.nodes.size() == 2, "clipboard has 2 nodes");
  check(clip.edges.size() == 1, "clipboard has 1 internal edge");
  check(clip.groups.size() == 1, "clipboard captured fully contained group");

  const auto pasted = paste_clipboard(g, clip, 40.0, 40.0);
  check(pasted.size() == 2, "paste returns 2 new node ids");
  check(g.nodes.size() == 6, "graph now has 6 nodes");
  check(g.edges.size() == 4, "graph now has 4 edges");
  check(g.groups.size() == 2, "paste cloned contained group");
  check(g.find_node(pasted[0])->x == g.find_node("n1")->x + 40.0, "pasted node offset X");

  // Cross-mode paste must be refused.
  WorkbenchGraph solver_g = make_solver_starter_graph(cat);
  check(paste_clipboard(solver_g, clip).empty(), "cross-mode paste refused");

  // Ungroup removes group without deleting nodes.
  check(ungroup(g, gid), "ungroup succeeds");
  check(g.groups.size() == 1, "1 group remains after ungroup");
  check(g.nodes.size() == 6, "ungroup keeps nodes intact");
}

void test_lane22_l0_actionable_hints() {
  ComponentCatalog cat = make_starter_catalog();
  WorkbenchGraph g = make_ml_starter_graph(cat);

  // 1. Out-of-bounds param must carry a non-empty hint naming valid bounds.
  WorkbenchGraph bad_param_g = g;
  bad_param_g.find_node_mut("n1")->params["depth"] = JsonValue::make_int(999);
  auto p_issues = validate_graph(bad_param_g, cat);
  check(has_errors(p_issues), "out-of-bounds param has error");
  bool found_param_hint = false;
  for (const auto& iss : p_issues) {
    if (iss.severity == IssueSeverity::Error && !iss.hint.empty()) {
      found_param_hint = true;
    }
  }
  check(found_param_hint, "out-of-bounds param error includes actionable hint");

  // 2. Shape rank mismatch must carry a non-empty hint.
  WorkbenchGraph bad_shape_g = g;
  bad_shape_g.nodes.push_back(make_node_from_spec(*cat.find("conv2d"), "n5"));
  bad_shape_g.edges.push_back({"e_bad", "n3", "y", "n5", "image", ""});
  auto s_issues = validate_graph(bad_shape_g, cat);
  bool found_shape_hint = false;
  for (const auto& iss : s_issues) {
    if (iss.severity == IssueSeverity::Error && !iss.hint.empty()) {
      found_shape_hint = true;
    }
  }
  check(found_shape_hint, "shape mismatch error includes actionable hint");

  // 3. Solver L0 port-edge violation must carry a non-empty hint.
  WorkbenchGraph solver_g = make_solver_starter_graph(cat);
  solver_g.edges[0].from_port = "out";
  solver_g.edges[0].to_port = "in";
  auto sol_issues = validate_graph(solver_g, cat);
  bool found_solver_hint = false;
  for (const auto& iss : sol_issues) {
    if (iss.severity == IssueSeverity::Error && !iss.hint.empty()) {
      found_solver_hint = true;
    }
  }
  check(found_solver_hint, "solver port-edge violation includes actionable hint");

  // 4. Cycle error must carry a non-empty hint.
  WorkbenchGraph cyclic_g = g;
  cyclic_g.edges.push_back({"e_cyc", "n4", "logits", "n1", "x", ""});
  auto cyc_issues = validate_graph(cyclic_g, cat);
  bool found_cycle_hint = false;
  for (const auto& iss : cyc_issues) {
    if (iss.severity == IssueSeverity::Error && !iss.hint.empty()) {
      found_cycle_hint = true;
    }
  }
  check(found_cycle_hint, "cycle error includes actionable hint");
}

void test_lane22_launch_payload_and_node_statuses() {
  ComponentCatalog cat = make_starter_catalog();
  WorkbenchGraph g = make_ml_starter_graph(cat);
  ExportOptions opts;
  opts.run_name = "lane22_dry_run";
  opts.seed = 42;

  ExportResult payload_res = build_l2_launch_payload(g, cat, opts, true, false);
  check(payload_res.ok, "dry-run launch payload built");
  const JsonValue& payload = payload_res.config;
  check(payload.find("dry_run")->bool_val == true, "payload defaults to dry_run=true");
  check(payload.find("gpu")->bool_val == false, "payload gpu=false");
  check(payload.find("spec")->find("schema")->str_val == kRunExportSchema,
        "payload embeds rp-workbench-run@1 spec");

  // Live per-node status derivation from run status + structured log lines.
  const std::vector<std::string> logs = {
      "[node:n1] done",
      "[node:n2] running",
      "[node:n3] queued",
      "[node:n4] failed",
  };
  const auto statuses = derive_node_statuses(g, "running", logs);
  check(statuses.at("n1") == NodeRunState::Done, "n1 derived as Done");
  check(statuses.at("n2") == NodeRunState::Running, "n2 derived as Running");
  check(statuses.at("n3") == NodeRunState::Queued, "n3 derived as Queued");
  check(statuses.at("n4") == NodeRunState::Failed, "n4 derived as Failed");

  const auto done_all = derive_node_statuses(g, "succeeded", {});
  check(done_all.at("n1") == NodeRunState::Done && done_all.at("n4") == NodeRunState::Done,
        "succeeded run marks all nodes Done");
}

void test_hitl_manual_prompt_compare_model() {
  ManualPromptCompareModel model;
  check(!ManualPromptCompareModel::kAutocompleteSupported,
        "ManualPromptCompareModel explicitly disables autocomplete");
  check(!model.autocomplete_enabled(), "autocomplete_enabled() is always false");

  // Live token & comma counts.
  const std::string pos_sample = "masterpiece, best quality, 1girl, solo, dark skin";
  model.set_positive_draft(pos_sample);
  model.set_negative_draft("3d, blurry, bad hands");
  const PromptStats pos_stats = model.positive_stats();
  check(pos_stats.comma_count == 4, "positive prompt comma_count == 4");
  check(pos_stats.clause_count == 5, "positive prompt clause_count == 5");
  check(pos_stats.token_count == 7, "positive prompt token_count == 7");
  check(pos_stats.char_count == pos_sample.size(), "positive prompt char_count matches length");

  const PromptStats neg_stats = model.negative_stats();
  check(neg_stats.comma_count == 2, "negative prompt comma_count == 2");
  check(neg_stats.clause_count == 3, "negative prompt clause_count == 3");

  // Token-level added/removed diff (comma-clause mode & whitespace fallback).
  {
    const PromptTokenDiff d = diff_prompt_tokens(
        "masterpiece, best quality, 1girl, pale skin, red eyes",
        "masterpiece, best quality, 1girl, dark skin, green eyes, crisp lineart");
    check(d.unchanged.size() == 3, "3 unchanged clauses");
    check(d.removed.size() == 2 && d.removed[0] == "pale skin" && d.removed[1] == "red eyes",
          "2 removed clauses captured");
    check(d.added.size() == 3 && d.added[0] == "dark skin" && d.added[1] == "green eyes" &&
              d.added[2] == "crisp lineart",
          "3 added clauses captured");
  }
  {
    const PromptTokenDiff ws = diff_prompt_tokens("1girl holding red sword", "1girl holding green pistol");
    check(ws.unchanged.size() == 2, "whitespace fallback preserves 2 unchanged words");
    check(ws.removed.size() == 2 && ws.added.size() == 2, "whitespace fallback detects word diff");
  }

  // Load synthetic experiments/log.jsonl + ComfyUI workflow JSON + thumbnail from temp directory.
  namespace fs = std::filesystem;
  const fs::path tmp_root = fs::temp_directory_path() / "rp_workbench_prompt_core_test";
  std::error_code ec;
  fs::remove_all(tmp_root, ec);
  fs::create_directories(tmp_root / "exp" / "wai16", ec);
  fs::create_directories(tmp_root / "scratch", ec);

  {
    std::ofstream wf(tmp_root / "exp" / "wai16" / "run_v1.api.json");
    wf << R"({
      "4": {"class_type": "CLIPTextEncode", "inputs": {"text": "masterpiece, best quality, 1girl, pale skin, red eyes"}},
      "5": {"class_type": "CLIPTextEncode", "inputs": {"text": "3d, blurry, extra fingers"}},
      "11": {"class_type": "AnimaRefPPM", "inputs": {"positive": ["4", 0], "negative": ["5", 0]}},
      "12": {"class_type": "KSampler", "inputs": {
        "positive": ["11", 1],
        "negative": ["11", 2],
        "sampler_name": "er_sde",
        "steps": 30,
        "cfg": 3.5,
        "scheduler": "simple",
        "seed": 101
      }}
    })";
  }
  {
    std::ofstream thumb(tmp_root / "scratch" / "run_v1_s101.png");
    thumb << "fake-png";
  }
  {
    std::ofstream log(tmp_root / "exp" / "log.jsonl");
    log << R"({"timestamp":"2026-12-28T10:00:00Z","workflow_path":"wai16/run_v1.api.json","backbone":"Anima-Gem-2.9B-v2","changes":"Baseline pass","seeds":[101,303],"outputs":["run_v1_s101.png"],"verdict":"baseline","runtime_s_warm":27.4,"peak_vram_mib":11200})"
        << "\n";
    log << R"({"ts":"2026-12-29T12:00:00Z","workflow":"wai16/run_v2.api.json","positive_prompt":"masterpiece, 1girl, tanned skin","negative_prompt":"3d, blurry","sampler":"euler_ancestral","steps":28,"cfg":6.5,"seed":"202","verdict":"accepted"})"
        << "\n";
  }

  std::string err;
  check(model.load_history_file((tmp_root / "exp" / "log.jsonl").string(),
                                {(tmp_root / "scratch").string()}, &err),
        "load_history_file loads log.jsonl");
  check(model.past_runs().size() == 2, "loaded 2 past runs");
  // Ordered newest-first.
  check(model.past_runs()[0].workflow_path == "wai16/run_v2.api.json",
        "newest run is selected first");
  check(model.past_runs()[1].workflow_path == "wai16/run_v1.api.json",
        "older run is second");
  check(model.past_runs()[1].sampler == "er_sde" && model.past_runs()[1].steps == 30 &&
            model.past_runs()[1].seed == "101, 303",
        "workflow JSON sampler/steps and log seeds extracted");
  check(model.past_runs()[1].positive_prompt.find("pale skin") != std::string::npos &&
            model.past_runs()[1].negative_prompt.find("extra fingers") != std::string::npos,
        "traced ComfyUI positive and negative prompts from workflow JSON");
  check(model.past_runs()[1].thumbnail_path.find("run_v1_s101.png") != std::string::npos,
        "resolved thumbnail path in search root");

  check(model.filter_run_indices("baseline").size() == 1, "filter_run_indices matches verdict");
  check(model.select_run(1), "select_run(1) succeeds");
  const PromptTokenDiff pos_diff = model.diff_positive_against_selected();
  check(!pos_diff.added.empty() && !pos_diff.removed.empty(),
        "diff_positive_against_selected computes added/removed vs manual draft");
  check(model.copy_selected_to_draft(true, true), "explicit copy_selected_to_draft succeeds");
  check(model.positive_draft().find("pale skin") != std::string::npos,
        "manual draft updated only on explicit copy");

  fs::remove_all(tmp_root, ec);
}

}  // namespace

int main() {
  test_json_roundtrip_and_locale_safety();
  test_starter_catalog_passes_l0();
  test_l0_spec_rejections();
  test_ml_model_mode_validation_and_export();
  test_solver_mode_l0_rules_and_export();
  test_lane22_undo_redo_history();
  test_lane22_copy_paste_and_groups();
  test_lane22_l0_actionable_hints();
  test_lane22_launch_payload_and_node_statuses();
  test_hitl_manual_prompt_compare_model();
  std::cout << "workbench_core_tests: " << g_checks << " checks passed\n";
  return 0;
}
