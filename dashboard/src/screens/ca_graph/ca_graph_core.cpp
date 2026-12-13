#include "ca_graph_core.hpp"

#include <algorithm>
#include <charconv>

#include "core/json/json_util.hpp"

namespace rp::dashboard::agents::knowledge {

namespace ju = rp::dashboard::json_util;

namespace {

std::string field(const ju::JsonValue& object, const char* key) {
  const ju::JsonValue* value = object.find(key);
  return value && value->is_string() ? value->as_string() : std::string();
}

bool parse_root(const std::string& body, ju::JsonValue& root, std::string* error) {
  std::string parse_error;
  if (!ju::json_parse(body, root, &parse_error)) {
    if (error) *error = "reply is not JSON: " + parse_error;
    return false;
  }
  return true;
}

std::vector<std::string> strings_at(const ju::JsonValue& object, const char* key) {
  std::vector<std::string> out;
  const ju::JsonValue* value = object.find(key);
  if (!value || !value->is_array()) return out;
  for (const ju::JsonValue& item : *value->as_array()) {
    if (item.is_string()) out.push_back(item.as_string());
  }
  return out;
}

int int_field(const ju::JsonValue& object, const char* key, int fallback) {
  const ju::JsonValue* value = object.find(key);
  if (!value || !value->is_number()) return fallback;
  return static_cast<int>(value->as_int(static_cast<int64_t>(value->as_double())));
}

double num_field(const ju::JsonValue& object, const char* key, double fallback) {
  const ju::JsonValue* value = object.find(key);
  if (!value || !value->is_number()) return fallback;
  return value->as_double();
}

Note note_from(const ju::JsonValue& item) {
  Note n;
  n.id = field(item, "id");
  n.title = field(item, "title");
  n.path = field(item, "path");
  n.body = field(item, "body");
  n.node_type = field(item, "node_type");
  n.supertags = strings_at(item, "supertags");
  n.created_at = num_field(item, "created_at", 0.0);
  n.updated_at = num_field(item, "updated_at", 0.0);
  if (const ju::JsonValue* hops = item.find("hops"); hops && hops->is_number()) {
    n.hops = static_cast<int>(hops->as_int(static_cast<int64_t>(hops->as_double())));
  }
  if (const ju::JsonValue* score = item.find("score"); score && score->is_number()) {
    n.has_score = true;
    n.score = score->as_double();
  } else if (const ju::JsonValue* similarity = item.find("similarity");
             similarity && similarity->is_number()) {
    n.has_score = true;
    n.score = similarity->as_double();
  }
  return n;
}

Edge edge_from(const ju::JsonValue& item) {
  return {field(item, "id"),           field(item, "from_id"),   field(item, "from_title"),
          field(item, "to_id"),        field(item, "to_title"),  field(item, "edge_type"),
          num_field(item, "created_at", 0.0)};
}

std::string enc(const std::string& text) { return ju::url_encode(text); }

std::string cut(const std::string& text, size_t max_chars) {
  size_t chars = 0;
  for (size_t i = 0; i < text.size(); ++i) {
    if ((static_cast<unsigned char>(text[i]) & 0xC0) == 0x80) continue;
    if (chars == max_chars) return text.substr(0, i) + "...";
    ++chars;
  }
  return text;
}

}  // namespace

bool parse_notes(const std::string& body, std::vector<Note>& out, std::string* error) {
  out.clear();
  ju::JsonValue root;
  if (!parse_root(body, root, error)) return false;
  if (!root.is_array()) {
    if (error) *error = "reply is not a JSON array";
    return false;
  }
  for (const ju::JsonValue& item : *root.as_array()) {
    if (item.is_object() && !field(item, "id").empty()) out.push_back(note_from(item));
  }
  return true;
}

bool parse_note(const std::string& body, Note& out, std::string* error) {
  ju::JsonValue root;
  if (!parse_root(body, root, error)) return false;
  if (!root.is_object()) {
    if (error) *error = "reply is not a JSON object";
    return false;
  }
  out = note_from(root);
  return true;
}

bool parse_hits(const std::string& body, std::vector<Note>& out, std::string* error) {
  return parse_notes(body, out, error);
}

bool parse_graph(const std::string& body, Graph& out, std::string* error) {
  out = Graph{};
  ju::JsonValue root;
  if (!parse_root(body, root, error)) return false;
  const ju::JsonValue* nodes = root.find("nodes");
  const ju::JsonValue* edges = root.find("edges");
  if (!root.is_object() || !nodes || !nodes->is_array() || !edges || !edges->is_array()) {
    if (error) *error = "reply is not a knowledge graph";
    return false;
  }
  out.node_id = field(root, "node_id");
  out.depth = int_field(root, "depth", 1);
  for (const ju::JsonValue& item : *nodes->as_array()) {
    if (item.is_object()) out.nodes.push_back(note_from(item));
  }
  for (const ju::JsonValue& item : *edges->as_array()) {
    if (item.is_object()) out.edges.push_back(edge_from(item));
  }
  if (const ju::JsonValue* hypers = root.find("hyperedges"); hypers && hypers->is_array()) {
    for (const ju::JsonValue& item : *hypers->as_array()) {
      if (!item.is_object()) continue;
      Hyperedge h;
      h.id = field(item, "id");
      h.title = field(item, "title");
      h.member_ids = strings_at(item, "member_ids");
      out.hyperedges.push_back(h);
    }
  }
  out.total_nodes = int_field(root, "total_nodes", static_cast<int>(out.nodes.size()));
  out.node_limit = int_field(root, "node_limit", 0);
  if (const ju::JsonValue* truncated = root.find("truncated"); truncated && truncated->is_bool()) {
    out.truncated = truncated->as_bool();
  }
  return true;
}

int clamp_depth(int depth) { return std::clamp(depth, kGraphDepthMin, kGraphDepthMax); }

std::string list_path() { return "/ca/knowledge/notes"; }

std::string search_path(SearchMode mode, const std::string& query, int limit) {
  if (query.empty()) return list_path();
  if (mode == SearchMode::kSemantic) {
    return "/ca/knowledge/search/semantic?query=" + enc(query) + "&limit=" + std::to_string(limit);
  }
  return "/ca/knowledge/search?query=" + enc(query);
}

std::string note_path(const std::string& note_id) { return "/ca/knowledge/notes/" + enc(note_id); }

std::string similar_path(const std::string& note_id, int k) {
  return note_path(note_id) + "/similar?k=" + std::to_string(k);
}

std::string graph_path(const std::string& note_id, int depth) {
  return "/ca/knowledge/graph?node_id=" + enc(note_id) + "&depth=" + std::to_string(clamp_depth(depth));
}

std::string vocabulary_path() { return "/ca/knowledge/vocabulary"; }

std::string note_label(const Note& note, size_t max_chars) {
  std::string text = note.title;
  if (text.empty()) {
    text = note.body.substr(0, note.body.find('\n'));
  }
  if (text.empty()) text = note.id.substr(0, 8);
  return cut(text, max_chars);
}

std::string tags_text(const Note& note) {
  std::string out;
  for (const std::string& tag : note.supertags) {
    if (!out.empty()) out += ", ";
    out += tag;
  }
  return out;
}

std::string score_text(const Note& note) {
  if (!note.has_score) return {};
  char text[32];
  const auto done = std::to_chars(text, text + sizeof text, note.score, std::chars_format::general, 3);
  return std::string(text, done.ptr);
}

std::string graph_summary(const Graph& graph) {
  std::string text = std::to_string(graph.nodes.size()) + " nodes, " +
                     std::to_string(graph.edges.size()) + " links, depth " + std::to_string(graph.depth);
  if (!graph.hyperedges.empty()) {
    text += ", " + std::to_string(graph.hyperedges.size()) + " hyperedges";
  }
  if (graph.truncated) {
    text += "; showing the nearest " + std::to_string(graph.nodes.size()) + " of " +
            std::to_string(graph.total_nodes) + " (server limit " + std::to_string(graph.node_limit) + ")";
  }
  return text;
}

memory::Graph to_memory_graph(const Graph& graph) {
  memory::Graph out;
  out.memory_id = graph.node_id;
  out.depth = graph.depth;
  out.total_nodes = graph.total_nodes;
  out.node_limit = graph.node_limit;
  out.truncated = graph.truncated;
  for (const Note& note : graph.nodes) {
    memory::Memory m;
    m.id = note.id;
    m.title = note.title;
    m.body = note.body;
    m.tags = note.supertags;
    m.tier = note.node_type.empty() ? "note" : note.node_type;
    m.hops = note.hops;
    m.has_score = note.has_score;
    m.score = note.score;
    out.nodes.push_back(m);
  }
  for (const Edge& edge : graph.edges) {
    out.links.push_back({edge.id, edge.from_id, edge.to_id, edge.edge_type, "", ""});
  }
  return out;
}

}  // namespace rp::dashboard::agents::knowledge
