#include "screens/workbench/workbench_spec.hpp"

#include <cmath>
#include <set>

#include "workbench_spec_detail.hpp"

namespace rp::dashboard::workbench {

bool parse_component_json(const JsonValue& doc, ComponentSpec* out,
                          std::vector<SpecIssue>* issues) {
  auto found = validate_component_json(doc);
  if (issues) *issues = found;
  if (!found.empty() || !out) return false;

  ComponentSpec c;
  c.schema = doc.find("schema")->str_val;
  c.id = doc.find("id")->str_val;
  c.kind = *kind_from_string(doc.find("kind")->str_val);
  c.name = doc.find("name")->str_val;
  c.factory = doc.find("factory")->str_val;
  if (const auto* origin = doc.find("origin"); origin && origin->is_string()) {
    c.origin = origin->str_val;
  }
  if (const auto* desc = doc.find("description"); desc && desc->is_string()) {
    c.description = desc->str_val;
  }
  if (const auto* tags = doc.find("tags"); tags && tags->is_array()) {
    for (const auto& t : tags->array_val) c.tags.push_back(t.str_val);
  }
  if (const auto* params = doc.find("params"); params && params->is_object()) {
    for (const auto& kv : params->object_val) {
      ParamSpec p;
      p.name = kv.first;
      p.type = *param_type_from_string(kv.second.find("type")->str_val);
      if (const auto* v = kv.second.find("low"); v && v->is_number()) p.low = v->as_number();
      if (const auto* v = kv.second.find("high"); v && v->is_number()) p.high = v->as_number();
      if (const auto* v = kv.second.find("log"); v && v->is_bool()) p.log = v->bool_val;
      if (const auto* v = kv.second.find("step"); v && v->is_number()) p.step = v->as_number();
      if (const auto* v = kv.second.find("choices"); v && v->is_array()) p.choices = v->array_val;
      if (const auto* v = kv.second.find("default"); v && !v->is_null()) p.default_value = *v;
      if (const auto* v = kv.second.find("doc"); v && v->is_string()) p.doc = v->str_val;
      c.params.push_back(std::move(p));
    }
  }
  if (const auto* ports = doc.find("ports"); ports && ports->is_array()) {
    for (const auto& pv : ports->array_val) {
      PortSpec p;
      p.name = pv.find("name")->str_val;
      p.direction = *port_direction_from_string(pv.find("direction")->str_val);
      p.dtype = pv.find("dtype")->str_val;
      if (const auto* v = pv.find("optional"); v && v->is_bool()) p.optional = v->bool_val;
      if (const auto* v = pv.find("doc"); v && v->is_string()) p.doc = v->str_val;
      if (const auto* sv = pv.find("shape"); sv && sv->is_array()) {
        p.has_shape = true;
        for (const auto& dim : sv->array_val) {
          if (dim.is_null()) {
            p.shape.push_back(std::nullopt);
          } else {
            p.shape.push_back(dim.int_val);
          }
        }
      }
      c.ports.push_back(std::move(p));
    }
  }
  *out = std::move(c);
  return true;
}

bool parse_catalog_json(const JsonValue& doc, ComponentCatalog* out,
                        std::vector<SpecIssue>* issues) {
  auto found = validate_catalog_json(doc);
  if (issues) *issues = found;
  if (!found.empty() || !out) return false;

  ComponentCatalog cat;
  cat.schema = doc.find("schema")->str_val;
  if (const auto* name = doc.find("name"); name && name->is_string()) {
    cat.name = name->str_val;
  }
  const auto* comps = doc.find("components");
  for (const auto& cv : comps->array_val) {
    ComponentSpec c;
    parse_component_json(cv, &c);
    cat.components.push_back(std::move(c));
  }
  *out = std::move(cat);
  return true;
}

bool load_catalog_text(const std::string& text, ComponentCatalog* out,
                       std::vector<SpecIssue>* issues) {
  JsonValue root;
  std::string perr;
  if (!parse_json(text, &root, &perr)) {
    if (issues) issues->push_back({"$", "JSON parse error: " + perr});
    return false;
  }
  // Accept either a catalog or a single component document.
  if (const auto* s = root.find("schema"); s && s->is_string() && s->str_val == kComponentSchema) {
    ComponentSpec one;
    if (!parse_component_json(root, &one, issues)) return false;
    ComponentCatalog cat;
    cat.name = one.id;
    cat.components.push_back(std::move(one));
    if (out) *out = std::move(cat);
    return true;
  }
  return parse_catalog_json(root, out, issues);
}

JsonValue component_to_json(const ComponentSpec& c) {
  JsonValue doc = JsonValue::make_object();
  doc.set("schema", JsonValue::make_string(kComponentSchema));
  doc.set("id", JsonValue::make_string(c.id));
  doc.set("kind", JsonValue::make_string(kind_to_string(c.kind)));
  doc.set("name", JsonValue::make_string(c.name));
  doc.set("factory", JsonValue::make_string(c.factory));

  JsonValue params = JsonValue::make_object();
  for (const auto& p : c.params) {
    JsonValue po = JsonValue::make_object();
    po.set("type", JsonValue::make_string(param_type_to_string(p.type)));
    if (p.low.has_value()) po.set("low", JsonValue::make_double(*p.low));
    if (p.high.has_value()) po.set("high", JsonValue::make_double(*p.high));
    if (p.log) po.set("log", JsonValue::make_bool(true));
    if (p.step.has_value()) po.set("step", JsonValue::make_double(*p.step));
    if (!p.choices.empty()) po.set("choices", JsonValue::make_array(p.choices));
    if (p.default_value.has_value()) po.set("default", *p.default_value);
    if (!p.doc.empty()) po.set("doc", JsonValue::make_string(p.doc));
    params.set(p.name, std::move(po));
  }
  doc.set("params", std::move(params));

  JsonValue ports = JsonValue::make_array();
  for (const auto& pt : c.ports) {
    JsonValue po = JsonValue::make_object();
    po.set("name", JsonValue::make_string(pt.name));
    po.set("direction", JsonValue::make_string(port_direction_to_string(pt.direction)));
    po.set("dtype", JsonValue::make_string(pt.dtype));
    if (pt.optional) po.set("optional", JsonValue::make_bool(true));
    if (pt.has_shape) {
      JsonValue sh = JsonValue::make_array();
      for (const auto& d : pt.shape) {
        sh.array_val.push_back(d.has_value() ? JsonValue::make_int(*d) : JsonValue::make_null());
      }
      po.set("shape", std::move(sh));
    }
    if (!pt.doc.empty()) po.set("doc", JsonValue::make_string(pt.doc));
    ports.array_val.push_back(std::move(po));
  }
  doc.set("ports", std::move(ports));

  if (!c.origin.empty()) doc.set("origin", JsonValue::make_string(c.origin));
  if (!c.tags.empty()) {
    JsonValue ta = JsonValue::make_array();
    for (const auto& t : c.tags) ta.array_val.push_back(JsonValue::make_string(t));
    doc.set("tags", std::move(ta));
  }
  if (!c.description.empty()) doc.set("description", JsonValue::make_string(c.description));
  return doc;
}

JsonValue catalog_to_json(const ComponentCatalog& cat) {
  JsonValue doc = JsonValue::make_object();
  doc.set("schema", JsonValue::make_string(kCatalogSchema));
  if (!cat.name.empty()) doc.set("name", JsonValue::make_string(cat.name));
  JsonValue comps = JsonValue::make_array();
  for (const auto& c : cat.components) comps.array_val.push_back(component_to_json(c));
  doc.set("components", std::move(comps));
  return doc;
}

ComponentCatalog make_starter_catalog() {
  ComponentCatalog cat;
  cat.name = "rogue-play-workbench-starter";

  // --- ML-Model Mode components (L1a zoo / pipeline) ---
  {
    ComponentSpec c;
    c.id = "linear";
    c.kind = ComponentKind::Layer;
    c.name = "Linear Projection";
    c.factory = "pipeline.src.ml.layers:Linear";
    c.origin = "zoo";
    c.tags = {"ml", "dense"};
    c.description = "Fully connected affine layer (y = xW^T + b).";
    c.params = {
        p_int("in_features", 1, 8192, 128, 1, "Input feature dimension"),
        p_int("out_features", 1, 8192, 128, 1, "Output feature dimension"),
        p_bool("bias", true, "Include learnable bias"),
    };
    c.ports = {
        make_port("x", PortDirection::In, "float32", {std::nullopt, std::nullopt}),
        make_port("y", PortDirection::Out, "float32", {std::nullopt, std::nullopt}),
    };
    cat.components.push_back(std::move(c));
  }
  {
    ComponentSpec c;
    c.id = "layer_norm";
    c.kind = ComponentKind::Layer;
    c.name = "LayerNorm";
    c.factory = "pipeline.src.ml.layers:LayerNorm";
    c.origin = "zoo";
    c.tags = {"ml", "norm"};
    c.description = "Per-token feature normalization.";
    c.params = {
        p_int("normalized_shape", 1, 8192, 128, 1, "Normalized feature size"),
        p_float("eps", 1e-8, 1e-2, 1e-5, 1e-5, true, "Numerical stability epsilon"),
    };
    c.ports = {
        make_port("x", PortDirection::In, "float32", {std::nullopt, std::nullopt}),
        make_port("y", PortDirection::Out, "float32", {std::nullopt, std::nullopt}),
    };
    cat.components.push_back(std::move(c));
  }
  {
    ComponentSpec c;
    c.id = "activation";
    c.kind = ComponentKind::Layer;
    c.name = "Activation";
    c.factory = "pipeline.src.ml.layers:Activation";
    c.origin = "zoo";
    c.tags = {"ml", "nonlinearity"};
    c.description = "Elementwise non-linear activation.";
    c.params = {
        p_cat("fn", {"relu", "gelu", "silu", "tanh"}, "gelu", "Activation function"),
    };
    c.ports = {
        make_port("x", PortDirection::In, "float32", {std::nullopt, std::nullopt}),
        make_port("y", PortDirection::Out, "float32", {std::nullopt, std::nullopt}),
    };
    cat.components.push_back(std::move(c));
  }
  {
    ComponentSpec c;
    c.id = "dropout";
    c.kind = ComponentKind::Layer;
    c.name = "Dropout";
    c.factory = "pipeline.src.ml.layers:Dropout";
    c.origin = "zoo";
    c.tags = {"ml", "regularization"};
    c.description = "Stochastic feature dropout during training.";
    c.params = {
        p_float("p", 0.0, 0.9, 0.1, 0.05, false, "Drop probability"),
    };
    c.ports = {
        make_port("x", PortDirection::In, "float32", {std::nullopt, std::nullopt}),
        make_port("y", PortDirection::Out, "float32", {std::nullopt, std::nullopt}),
    };
    cat.components.push_back(std::move(c));
  }
  {
    ComponentSpec c;
    c.id = "conv2d";
    c.kind = ComponentKind::Layer;
    c.name = "Conv2D";
    c.factory = "pipeline.src.ml.layers:Conv2D";
    c.origin = "zoo";
    c.tags = {"ml", "vision"};
    c.description = "2D spatial convolution over NCHW feature maps.";
    c.params = {
        p_int("in_channels", 1, 2048, 3, 1, "Input channels"),
        p_int("out_channels", 1, 2048, 64, 1, "Output channels"),
        p_int("kernel_size", 1, 11, 3, 2, "Square kernel width"),
        p_int("stride", 1, 4, 1, 1, "Convolution stride"),
    };
    c.ports = {
        make_port("image", PortDirection::In, "float32",
                  {std::nullopt, std::nullopt, std::nullopt, std::nullopt}),
        make_port("features", PortDirection::Out, "float32",
                  {std::nullopt, std::nullopt, std::nullopt, std::nullopt}),
    };
    cat.components.push_back(std::move(c));
  }
  {
    ComponentSpec c;
    c.id = "mlp_backbone";
    c.kind = ComponentKind::Model;
    c.name = "MLP Backbone";
    c.factory = "pipeline.src.ml.models:MlpBackbone";
    c.origin = "zoo";
    c.tags = {"ml", "model"};
    c.description = "Multi-layer perceptron feature extractor.";
    c.params = {
        p_int("hidden_dim", 16, 4096, 256, 16, "Hidden layer width"),
        p_int("depth", 1, 16, 3, 1, "Number of hidden blocks"),
        p_float("dropout", 0.0, 0.7, 0.1, 0.05, false, "Hidden dropout"),
    };
    c.ports = {
        make_port("x", PortDirection::In, "float32", {std::nullopt, std::nullopt}),
        make_port("emb", PortDirection::Out, "float32", {std::nullopt, std::nullopt}),
    };
    cat.components.push_back(std::move(c));
  }
  {
    ComponentSpec c;
    c.id = "classifier_head";
    c.kind = ComponentKind::Model;
    c.name = "Classifier Head";
    c.factory = "pipeline.src.ml.models:ClassifierHead";
    c.origin = "zoo";
    c.tags = {"ml", "head"};
    c.description = "Linear classification head producing class logits.";
    c.params = {
        p_int("num_classes", 2, 1024, 10, 1, "Number of output classes"),
    };
    c.ports = {
        make_port("features", PortDirection::In, "float32", {std::nullopt, std::nullopt}),
        make_port("logits", PortDirection::Out, "float32", {std::nullopt, std::nullopt}),
    };
    cat.components.push_back(std::move(c));
  }

  // --- Solver Mode components (L1b optim, zero ports per L0 spec) ---
  {
    ComponentSpec c;
    c.id = "alns_solver";
    c.kind = ComponentKind::Solver;
    c.name = "ALNS Solver";
    c.factory = "pipeline.src.optimization.alns:ALNS";
    c.origin = "optim";
    c.tags = {"routing", "alns"};
    c.description = "Adaptive Large Neighborhood Search framework.";
    c.params = {
        p_int("max_iterations", 10, 100000, 1000, 50, "Maximum ALNS iterations"),
        p_float("reaction_factor", 0.01, 0.5, 0.1, 0.01, false, "Weight update decay"),
        p_cat("acceptance", {"lahc", "ta", "gd", "rrt", "oi"}, "lahc", "Acceptance criterion"),
    };
    cat.components.push_back(std::move(c));
  }
  {
    ComponentSpec c;
    c.id = "sa_optimizer";
    c.kind = ComponentKind::Optimizer;
    c.name = "Simulated Annealing";
    c.factory = "pipeline.src.optimization.meta.sa:SimulatedAnnealing";
    c.origin = "optim";
    c.tags = {"metaheuristic", "hpo"};
    c.description = "General-purpose Simulated Annealing optimizer.";
    c.params = {
        p_float("initial_temperature", 1e-3, 1e4, 100.0, 1.0, true, "Initial temperature"),
        p_float("cooling_rate", 0.5, 0.999, 0.95, 0.005, false, "Geometric cooling factor"),
        p_int("moves_per_temperature", 1, 200, 1, 1, "Moves at each temperature"),
    };
    cat.components.push_back(std::move(c));
  }
  {
    ComponentSpec c;
    c.id = "de_optimizer";
    c.kind = ComponentKind::Optimizer;
    c.name = "Differential Evolution";
    c.factory = "pipeline.src.optimization.meta.de:DifferentialEvolution";
    c.origin = "optim";
    c.tags = {"metaheuristic", "hpo", "population"};
    c.description = "Population-based Differential Evolution optimizer.";
    c.params = {
        p_int("pop_size", 4, 300, 50, 2, "Population size"),
        p_float("mutation_factor", 0.1, 2.0, 0.8, 0.05, false, "Differential weight F"),
        p_float("crossover_rate", 0.0, 1.0, 0.9, 0.05, false, "Crossover probability CR"),
    };
    cat.components.push_back(std::move(c));
  }
  {
    ComponentSpec c;
    c.id = "capacity_cut";
    c.kind = ComponentKind::Cut;
    c.name = "Capacity Cut";
    c.factory = "pipeline.src.optimization.exact.cuts:RoundedCapacityCutEngine";
    c.origin = "optim";
    c.tags = {"cut", "exact"};
    c.description = "Rounded capacity inequalities separator.";
    c.params = {
        p_float("min_violation", 1e-4, 0.5, 0.01, 0.005, false, "Minimum cut violation"),
    };
    cat.components.push_back(std::move(c));
  }
  {
    ComponentSpec c;
    c.id = "subset_row_cut";
    c.kind = ComponentKind::Cut;
    c.name = "Subset-Row Cut";
    c.factory = "pipeline.src.optimization.exact.cuts:SubsetRowCutEngine";
    c.origin = "optim";
    c.tags = {"cut", "exact"};
    c.description = "Chvatal-Gomory rank-1 subset-row inequalities.";
    c.params = {
        p_int("max_nodes", 6, 60, 24, 1, "Largest node set considered"),
        p_float("min_violation", 1e-6, 0.1, 1e-4, 1e-4, false, "Minimum cut violation"),
    };
    cat.components.push_back(std::move(c));
  }
  {
    ComponentSpec c;
    c.id = "shaw_destroy";
    c.kind = ComponentKind::Operator;
    c.name = "Shaw Destroy";
    c.factory = "pipeline.src.optimization.operators.destroy.shaw:shaw_removal";
    c.origin = "optim";
    c.tags = {"destroy", "alns"};
    c.description = "Relatedness-based ALNS destroy operator.";
    c.params = {
        p_float("randomization_factor", 1.0, 10.0, 2.0, 0.5, false, "Selection determinism exponent"),
    };
    cat.components.push_back(std::move(c));
  }
  {
    ComponentSpec c;
    c.id = "regret_repair";
    c.kind = ComponentKind::Operator;
    c.name = "Regret-k Repair";
    c.factory = "pipeline.src.optimization.operators.repair.regret:regret_k_insertion";
    c.origin = "optim";
    c.tags = {"repair", "alns"};
    c.description = "Regret-k insertion ALNS repair operator.";
    c.params = {
        p_int("k", 2, 6, 2, 1, "Regret lookahead k"),
    };
    cat.components.push_back(std::move(c));
  }

  return cat;
}

}  // namespace rp::dashboard::workbench
