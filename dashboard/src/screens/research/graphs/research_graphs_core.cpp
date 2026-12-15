#include "screens/research/graphs/research_graphs_core.hpp"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <limits>
#include <set>
#include <system_error>
#include <utility>
#include "research_graphs_core_detail.hpp"



namespace rp::dashboard::research_graphs {
using namespace detail_research_graphs_core;



// ---------------------------------------------------------------------------
// object_info
// ---------------------------------------------------------------------------
const InputSpec* ClassSpec::input(const std::string& n) const {
  for (const auto& i : inputs) {
    if (i.name == n) return &i;
  }
  return nullptr;
}

const ClassSpec* ObjectInfo::find(const std::string& class_type) const {
  auto it = classes.find(class_type);
  return it == classes.end() ? nullptr : &it->second;
}

bool parse_object_info(const JsonValue& root, ObjectInfo* out, std::string* error) {
  if (!root.is_object()) {
    if (error) *error = "object_info is not a JSON object";
    return false;
  }
  ObjectInfo info;
  for (const auto& [name, def] : root.members) {
    if (!def.is_object()) continue;
    ClassSpec cls;
    cls.name = name;
    if (const auto* v = def.find("display_name"); v && v->is_string()) cls.display_name = v->text;
    if (const auto* v = def.find("category"); v && v->is_string()) cls.category = v->text;
    if (const auto* v = def.find("output_node"); v && v->is_bool()) cls.output_node = v->boolean;
    if (const auto* v = def.find("output"); v && v->is_array()) {
      for (const auto& o : v->items) cls.outputs.push_back(o.is_string() ? o.text : "COMBO");
    }
    if (const auto* v = def.find("output_name"); v && v->is_array()) {
      for (const auto& o : v->items) cls.output_names.push_back(o.is_string() ? o.text : "");
    }
    if (const auto* in = def.find("input"); in && in->is_object()) {
      read_input_group(in->find("required"), true, &cls);
      read_input_group(in->find("optional"), false, &cls);
    }
    info.classes.emplace(name, std::move(cls));
  }
  *out = std::move(info);
  return true;
}

bool parse_object_info(const std::string& json_text, ObjectInfo* out, std::string* error) {
  JsonValue root;
  std::string err;
  if (!parse_json(json_text, &root, &err)) {
    if (error) *error = "object_info JSON: " + err;
    return false;
  }
  return parse_object_info(root, out, error);
}

// ---------------------------------------------------------------------------
// Names
// ---------------------------------------------------------------------------
const char* category_name(NodeCategory c) {
  switch (c) {
    case NodeCategory::Loader: return "loader";
    case NodeCategory::Conditioning: return "conditioning";
    case NodeCategory::Sampling: return "sampling";
    case NodeCategory::LatentImage: return "latent/image";
    case NodeCategory::Adapter: return "ipadapter/lora";
    case NodeCategory::Output: return "output";
    case NodeCategory::Other: return "other";
  }
  return "other";
}

const char* literal_type_name(LiteralType t) {
  switch (t) {
    case LiteralType::Int: return "int";
    case LiteralType::Float: return "float";
    case LiteralType::Bool: return "bool";
    case LiteralType::String: return "string";
    case LiteralType::Null: return "null";
    case LiteralType::Other: return "json";
  }
  return "json";
}

NodeCategory classify_node(const std::string& class_type, const ClassSpec* spec) {
  if (spec && spec->output_node) return NodeCategory::Output;
  const std::string n = lower(class_type);
  if (contains(n, "save") || contains(n, "preview")) return NodeCategory::Output;
  if (contains(n, "ipadapter") || contains(n, "lora") || contains(n, "clipvision") ||
      contains(n, "insightface")) {
    return NodeCategory::Adapter;
  }
  if (contains(n, "controlnet") || contains(n, "conditioning") || contains(n, "textencode")) {
    return NodeCategory::Conditioning;
  }
  if (contains(n, "loader") || n.rfind("load", 0) == 0) return NodeCategory::Loader;
  if (contains(n, "sampler") || contains(n, "scheduler") || contains(n, "guider") ||
      contains(n, "sigmas") || contains(n, "noise")) {
    return NodeCategory::Sampling;
  }
  if (contains(n, "latent") || contains(n, "vae") || contains(n, "image") || contains(n, "upscale") ||
      contains(n, "mask")) {
    return NodeCategory::LatentImage;
  }
  if (spec) {
    const std::string c = lower(spec->category);
    if (contains(c, "ipadapter") || contains(c, "lora")) return NodeCategory::Adapter;
    if (c.rfind("loaders", 0) == 0) return NodeCategory::Loader;
    if (c.rfind("conditioning", 0) == 0) return NodeCategory::Conditioning;
    if (c.rfind("sampling", 0) == 0) return NodeCategory::Sampling;
    if (c.rfind("latent", 0) == 0 || c.rfind("image", 0) == 0) return NodeCategory::LatentImage;
  }
  return NodeCategory::Other;
}

// ---------------------------------------------------------------------------
// Workflow
// ---------------------------------------------------------------------------
const GraphInput* GraphNode::input(const std::string& n) const {
  for (const auto& i : inputs) {
    if (i.name == n) return &i;
  }
  return nullptr;
}

const GraphNode* Workflow::node(const std::string& id) const {
  const int i = node_index(id);
  return i < 0 ? nullptr : &nodes_[static_cast<size_t>(i)];
}

int Workflow::node_index(const std::string& id) const {
  for (size_t i = 0; i < nodes_.size(); ++i) {
    if (nodes_[i].id == id) return static_cast<int>(i);
  }
  return -1;
}

void Workflow::rebuild(const ObjectInfo* info) {
  nodes_.clear();
  edges_.clear();
  for (const auto& [id, nv] : doc_.members) {
    GraphNode node;
    node.id = id;
    if (const auto* ct = nv.find("class_type"); ct && ct->is_string()) node.class_type = ct->text;
    if (const auto* meta = nv.find("_meta"); meta && meta->is_object()) {
      if (const auto* t = meta->find("title"); t && t->is_string()) node.title = t->text;
    }
    if (const auto* inputs = nv.find("inputs"); inputs && inputs->is_object()) {
      for (const auto& [name, v] : inputs->members) {
        node.inputs.push_back(make_input(name, v));
        const auto& in = node.inputs.back();
        if (in.is_link) edges_.push_back(GraphEdge{in.link_node, in.link_output, id, name});
      }
    }
    nodes_.push_back(std::move(node));
  }
  apply_categories(info);
}

void Workflow::apply_categories(const ObjectInfo* info) {
  for (auto& n : nodes_) n.category = classify_node(n.class_type, info ? info->find(n.class_type) : nullptr);
}

bool Workflow::set_literal(const std::string& node_id, const std::string& input, const std::string& text,
                           std::string* error) {
  auto fail = [&](const std::string& m) {
    if (error) *error = m;
    return false;
  };
  JsonValue* nv = doc_.find(node_id);
  if (!nv) return fail("no node " + node_id);
  JsonValue* inputs = nv->find("inputs");
  if (!inputs || !inputs->is_object()) return fail("node " + node_id + " has no inputs");
  JsonValue* v = inputs->find(input);
  if (!v) return fail("node " + node_id + " has no input " + input);
  if (is_link_value(*v)) return fail(input + " is a link, not a literal value");

  JsonValue next;
  const std::string t = trim(text);
  switch (literal_type_of(*v)) {
    case LiteralType::Int: {
      std::string digits = t;
      bool neg = false;
      if (!digits.empty() && (digits[0] == '-' || digits[0] == '+')) {
        neg = digits[0] == '-';
        digits.erase(0, 1);
      }
      if (!all_digits(digits)) return fail(input + " is an integer; \"" + text + "\" is not");
      digits.erase(0, std::min(digits.find_first_not_of('0'), digits.size() - 1));
      if (digits == "0") neg = false;
      next = JsonValue::make_number_text((neg ? "-" : "") + digits);
      break;
    }
    case LiteralType::Float: {
      double d = 0;
      std::string s = t;
      if (!s.empty() && s[0] == '+') s.erase(0, 1);
      if (!to_double(s, &d) || !std::isfinite(d)) return fail(input + " is a number; \"" + text + "\" is not");
      next = JsonValue::make_number_text(format_float(d));
      break;
    }
    case LiteralType::Bool: {
      const std::string l = lower(t);
      if (l == "true" || l == "1") next = JsonValue::make_bool(true);
      else if (l == "false" || l == "0") next = JsonValue::make_bool(false);
      else return fail(input + " is true/false; \"" + text + "\" is not");
      break;
    }
    case LiteralType::String:
      next = JsonValue::make_string(text);
      break;
    case LiteralType::Null:
    case LiteralType::Other: {
      std::string err;
      if (!parse_json(text, &next, &err)) return fail(input + " needs JSON: " + err);
      if (is_link_value(next)) return fail(input + ": a literal cannot be turned into a link here");
      break;
    }
  }
  if (json_equal(*v, next)) return true;  // keep the source spelling
  *v = std::move(next);
  const int ni = node_index(node_id);
  if (ni >= 0) {
    for (auto& gi : nodes_[static_cast<size_t>(ni)].inputs) {
      if (gi.name == input) {
        const NodeCategory keep = nodes_[static_cast<size_t>(ni)].category;
        gi = make_input(input, *v);
        nodes_[static_cast<size_t>(ni)].category = keep;
      }
    }
  }
  return true;
}

FileFormat detect_format(const JsonValue& root) {
  if (!root.is_object()) return FileFormat::Unknown;
  const auto* nodes = root.find("nodes");
  const auto* links = root.find("links");
  if ((nodes && nodes->is_array()) || (links && links->is_array())) return FileFormat::Ui;
  if (const auto* f = root.find("format"); f && f->is_string() && f->text.rfind("rp-comfy-segments", 0) == 0) {
    return FileFormat::Segments;
  }
  if (root.members.empty()) return FileFormat::Unknown;
  for (const auto& m : root.members) {
    if (!m.second.is_object() || !m.second.find("class_type")) return FileFormat::Unknown;
  }
  return FileFormat::Api;
}

bool parse_workflow(const std::string& text, Workflow* out, std::string* error) {
  auto fail = [&](const std::string& m) {
    if (error) *error = m;
    return false;
  };
  JsonValue root;
  std::string err;
  if (!parse_json(text, &root, &err)) return fail("Not valid JSON: " + err);
  if (!root.is_object()) return fail("API graph must be a JSON object of node id to node");
  switch (detect_format(root)) {
    case FileFormat::Ui:
      return fail(
          "This is a ComfyUI UI-format file (the browser \"Save\" file, with top-level \"nodes\"/\"links\" "
          "arrays). Open it in ComfyUI and use Save (API Format), then open that file here.");
    case FileFormat::Segments:
      return fail(
          "This is a Rogue Play segment template (rp-comfy-segments@1), not an API-format graph. "
          "run_batch.py assembles it into an API graph per prompt; open an API-format export instead.");
    default:
      break;
  }
  if (root.members.empty()) return fail("API graph must be a non-empty JSON object of node id to node");
  std::set<std::string> seen;
  for (const auto& [id, nv] : root.members) {
    if (!seen.insert(id).second) return fail("node \"" + id + "\": duplicate node id");
    if (!nv.is_object()) return fail("node \"" + id + "\": node is not an object");
    const auto* ct = nv.find("class_type");
    if (!ct || !ct->is_string() || ct->text.empty()) return fail("node \"" + id + "\": missing class_type");
    const auto* in = nv.find("inputs");
    if (!in || !in->is_object()) return fail("node \"" + id + "\": missing inputs object");
  }
  Workflow wf;
  wf.doc_ = std::move(root);
  wf.original_ = wf.doc_;
  wf.rebuild(nullptr);
  *out = std::move(wf);
  return true;
}

// ---------------------------------------------------------------------------
// Validation
// ---------------------------------------------------------------------------
bool has_errors(const std::vector<Issue>& issues) {
  return std::any_of(issues.begin(), issues.end(), [](const Issue& i) { return i.severity == Severity::Error; });
}

std::string format_issue(const Issue& issue) {
  std::string s = issue.severity == Severity::Error ? "error: " : "warning: ";
  s += "node " + issue.node_id;
  if (!issue.input.empty()) s += "." + issue.input;
  s += ": " + issue.message;
  return s;
}


std::vector<Issue> validate(const Workflow& wf, const ObjectInfo* info) {
  if (info && info->empty()) info = nullptr;
  std::vector<Issue> out;
  auto add = [&](Severity s, const std::string& node, const std::string& input, std::string msg) {
    out.push_back(Issue{s, node, input, std::move(msg)});
  };
  const JsonValue& doc = wf.document();
  bool any_output = false;
  for (const auto& node : wf.nodes()) {
    const ClassSpec* spec = info ? info->find(node.class_type) : nullptr;
    if (info && !spec) {
      add(Severity::Error, node.id, "", "unknown class_type \"" + node.class_type + "\" (not installed on this ComfyUI)");
    }
    if (spec && spec->output_node) any_output = true;
    const JsonValue* raw_inputs = nullptr;
    if (const auto* nv = doc.find(node.id)) raw_inputs = nv->find("inputs");
    for (const auto& in : node.inputs) {
      const InputSpec* ispec = spec ? spec->input(in.name) : nullptr;
      const JsonValue* raw = raw_inputs ? raw_inputs->find(in.name) : nullptr;
      if (in.is_link) {
        if (in.link_node == node.id) {
          add(Severity::Error, node.id, in.name, "links to its own node");
          continue;
        }
        const GraphNode* src = wf.node(in.link_node);
        if (!src) {
          add(Severity::Error, node.id, in.name, "links to missing node " + in.link_node);
          continue;
        }
        if (in.link_output < 0) {
          add(Severity::Error, node.id, in.name, "negative output index " + std::to_string(in.link_output));
          continue;
        }
        if (const ClassSpec* sspec = info ? info->find(src->class_type) : nullptr) {
          if (static_cast<size_t>(in.link_output) >= sspec->outputs.size()) {
            add(Severity::Error, node.id, in.name,
                "output index " + std::to_string(in.link_output) + " out of range (" + src->class_type + " has " +
                    std::to_string(sspec->outputs.size()) + " output" + (sspec->outputs.size() == 1 ? "" : "s") + ")");
          } else if (ispec && !types_compatible(ispec->type, sspec->outputs[static_cast<size_t>(in.link_output)])) {
            add(Severity::Warning, node.id, in.name,
                "expects " + ispec->type + " but node " + src->id + "[" + std::to_string(in.link_output) +
                    "] gives " + sspec->outputs[static_cast<size_t>(in.link_output)]);
          }
        }
        continue;
      }
      if (raw && is_malformed_link(*raw)) {
        add(Severity::Error, node.id, in.name,
            "dangling link " + compact_json(*raw) + " (a link is [\"node_id\", output_index])");
        continue;
      }
      if (in.type == LiteralType::String && in.display.find("${") != std::string::npos) {
        add(Severity::Error, node.id, in.name, "unsubstituted ${ token");
      }
      if (!ispec) continue;
      if (!ispec->choices.empty() && in.type == LiteralType::String &&
          std::find(ispec->choices.begin(), ispec->choices.end(), in.display) == ispec->choices.end()) {
        add(Severity::Warning, node.id, in.name, "\"" + in.display + "\" is not one of the installed choices");
      }
      if (ispec->type == "INT" && in.type == LiteralType::Float) {
        add(Severity::Warning, node.id, in.name, "INT input holds a float literal");
      }
      if ((ispec->type == "INT" || ispec->type == "FLOAT") && (in.type == LiteralType::Int || in.type == LiteralType::Float)) {
        double d = 0;
        if (to_double(in.display, &d)) {
          if (ispec->has_min && d < ispec->min) add(Severity::Warning, node.id, in.name, "below minimum");
          if (ispec->has_max && d > ispec->max) add(Severity::Warning, node.id, in.name, "above maximum");
        }
      }
    }
    if (spec) {
      for (const auto& is : spec->inputs) {
        if (is.required && !node.input(is.name)) {
          add(Severity::Error, node.id, is.name, "required input missing");
        }
      }
    }
  }
  for (const auto& id : nodes_in_cycles(wf)) add(Severity::Error, id, "", "part of a cycle (ComfyUI cannot run it)");
  if (info && !wf.nodes().empty() && !any_output) {
    add(Severity::Error, wf.nodes().front().id, "", "graph has no output node (ComfyUI: \"Prompt has no outputs\")");
  }
  // Stable order: document order of the node, then insertion order.
  std::stable_sort(out.begin(), out.end(), [&](const Issue& a, const Issue& b) {
    return wf.node_index(a.node_id) < wf.node_index(b.node_id);
  });
  return out;
}

// ---------------------------------------------------------------------------
// Layout
// ---------------------------------------------------------------------------
bool natural_id_less(const std::string& a, const std::string& b) {
  const bool da = all_digits(a), db = all_digits(b);
  if (da && db) {
    const auto strip = [](const std::string& s) {
      const size_t p = s.find_first_not_of('0');
      return p == std::string::npos ? std::string("0") : s.substr(p);
    };
    const std::string sa = strip(a), sb = strip(b);
    if (sa.size() != sb.size()) return sa.size() < sb.size();
    if (sa != sb) return sa < sb;
    return a < b;
  }
  if (da != db) return da;
  return a < b;
}

int used_output_count(const Workflow& wf, const std::string& node_id) {
  long long hi = -1;
  for (const auto& e : wf.edges()) {
    if (e.from_node == node_id && e.from_output >= 0 && e.from_output < 64) hi = std::max(hi, e.from_output);
  }
  return static_cast<int>(hi + 1);
}

double node_height(const GraphNode& node, const LayoutParams& p, int output_rows) {
  const size_t rows = std::max<size_t>({node.inputs.size(), static_cast<size_t>(std::max(output_rows, 0)), size_t{1}});
  return p.header_height + static_cast<double>(rows) * p.row_height + 10;
}

}  // namespace rp::dashboard::research_graphs
