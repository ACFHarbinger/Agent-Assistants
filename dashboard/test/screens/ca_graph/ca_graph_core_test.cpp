// Qt-free tests for the ca-graph core: parsing, paths, display helpers and
// the mapping onto the memory graph layout.

#include <iostream>
#include <string>

#include "screens/ca_graph/ca_graph_core.hpp"

namespace {

int g_failures = 0;

void check(bool cond, const std::string& msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    ++g_failures;
  }
}

using namespace rp::dashboard::agents::knowledge;

const char* kNote = R"({"id":"n1","title":"Sparse gradients","path":"sparse.md","body":"Adam fails.",
  "node_type":"note","supertags":["Idea"],"created_at":1.0,"updated_at":2.0)";

}  // namespace

int main() {
  std::vector<Note> notes;
  check(parse_notes(std::string("[") + kNote + "}]", notes), "list parses");
  check(notes.size() == 1 && notes[0].supertags.size() == 1 && notes[0].supertags[0] == "Idea",
        "supertags decoded");
  check(notes[0].hops == -1 && !notes[0].has_score, "no hops, no score");
  check(parse_notes(std::string("[") + kNote + R"(,"score":0.7349}])", notes) && notes[0].has_score &&
            score_text(notes[0]) == "0.735",
        "search hits carry a score");
  std::string error;
  check(!parse_notes("{}", notes, &error) && !error.empty(), "an object is not a list");

  Note one;
  check(parse_note(std::string(kNote) + "}", one) && one.id == "n1", "one record");
  check(note_label(one) == "Sparse gradients", "label is the title");
  check(tags_text(one) == "Idea", "tags text");

  Graph graph;
  check(parse_graph(std::string(R"({"node_id":"n1","depth":2,"nodes":[)") + kNote +
                        R"(,"hops":0}],"edges":[{"id":"e1","from_id":"n1","from_title":"A","to_id":"n2",
                          "to_title":"B","edge_type":"related","created_at":1.0}],
                          "hyperedges":[{"id":"h1","title":"pair","member_ids":["n1","n2"]}],
                          "total_nodes":9,"node_limit":200,"truncated":true})",
                    graph),
        "graph parses");
  check(graph.depth == 2 && graph.nodes.size() == 1 && graph.nodes[0].hops == 0 && graph.truncated &&
            graph.hyperedges.size() == 1 && graph.hyperedges[0].member_ids.size() == 2,
        "graph fields");
  check(graph.edges.size() == 1 && graph.edges[0].edge_type == "related", "one typed edge");
  check(graph_summary(graph).find("hyperedges") != std::string::npos, "summary names hyperedges");
  check(graph_summary(graph).find("nearest 1 of 9") != std::string::npos, "summary says the reply was cut");
  Graph refused;
  check(!parse_graph(R"({"nodes":1})", refused, &error), "a non-graph is refused");

  check(list_path() == "/ca/knowledge/notes", "plain list");
  check(search_path(SearchMode::kPlain, "") == list_path(), "empty query lists");
  check(search_path(SearchMode::kPlain, "a b") == "/ca/knowledge/search?query=a%20b", "plain search");
  check(search_path(SearchMode::kSemantic, "x") ==
            "/ca/knowledge/search/semantic?query=x&limit=30",
        "semantic search");
  check(graph_path("n1", 9) == "/ca/knowledge/graph?node_id=n1&depth=3", "depth clamped up to 3");
  check(similar_path("n 1", 5) == "/ca/knowledge/notes/n%201/similar?k=5", "similar path");
  check(clamp_depth(0) == 1 && clamp_depth(2) == 2, "depth clamp");

  const rp::dashboard::agents::memory::Graph mapped = to_memory_graph(graph);
  check(mapped.memory_id == "n1" && mapped.nodes.size() == 1 && mapped.links.size() == 1,
        "maps onto the memory graph");
  check(mapped.links[0].relation == "related" && mapped.nodes[0].hops == 0, "edge type becomes relation");
  const auto places = rp::dashboard::agents::memory::layout_graph(mapped);
  check(places.size() == 1 && places[0].x == 0.0 && places[0].y == 0.0, "single node at the origin");

  if (g_failures == 0) {
    std::cout << "ca_graph_core_tests: all tests passed\n";
    return 0;
  }
  std::cerr << "ca_graph_core_tests: " << g_failures << " failure(s)\n";
  return 1;
}
