#pragma once

// Qt-free core of the "ca-graph" screen: the Second-Mind knowledge graph.
// Parses /ca/knowledge replies and maps a neighbourhood onto the memory graph
// layout (ca_memory_core) so MemoryGraphView can draw it.

#include <string>
#include <vector>

#include "screens/ca_memory/ca_memory_core.hpp"

namespace rp::dashboard::agents::knowledge {

struct Note {
  std::string id;
  std::string title;
  std::string path;
  std::string body;
  std::string node_type;
  std::vector<std::string> supertags;
  double created_at = 0.0;
  double updated_at = 0.0;
  int hops = -1;
  bool has_score = false;
  double score = 0.0;
};

struct Edge {
  std::string id;
  std::string from_id;
  std::string from_title;
  std::string to_id;
  std::string to_title;
  std::string edge_type;
  double created_at = 0.0;
};

struct Hyperedge {
  std::string id;
  std::string title;
  std::vector<std::string> member_ids;
};

struct Graph {
  std::string node_id;
  int depth = 1;
  std::vector<Note> nodes;
  std::vector<Edge> edges;
  std::vector<Hyperedge> hyperedges;
  int total_nodes = 0;
  int node_limit = 0;
  bool truncated = false;
};

enum class SearchMode { kPlain, kSemantic };

inline constexpr int kSearchLimit = 30;
inline constexpr int kGraphDepthMin = 1;
inline constexpr int kGraphDepthMax = 3;

bool parse_notes(const std::string& body, std::vector<Note>& out, std::string* error = nullptr);
bool parse_note(const std::string& body, Note& out, std::string* error = nullptr);
bool parse_graph(const std::string& body, Graph& out, std::string* error = nullptr);
bool parse_hits(const std::string& body, std::vector<Note>& out, std::string* error = nullptr);

std::string list_path();
std::string search_path(SearchMode mode, const std::string& query, int limit = kSearchLimit);
std::string note_path(const std::string& note_id);
std::string similar_path(const std::string& note_id, int k = 10);
std::string graph_path(const std::string& note_id, int depth);
std::string vocabulary_path();
int clamp_depth(int depth);

std::string note_label(const Note& note, size_t max_chars = 60);
std::string tags_text(const Note& note);
std::string score_text(const Note& note);
std::string graph_summary(const Graph& graph);

// Reuse the memory graph widget: same radial layout, ids as node ids.
memory::Graph to_memory_graph(const Graph& graph);

}  // namespace rp::dashboard::agents::knowledge
