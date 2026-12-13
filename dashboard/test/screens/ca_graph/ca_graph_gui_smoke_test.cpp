// Offscreen smoke test for the ca-graph screen. No server: replies are fed in.

#include <QApplication>
#include <QTest>

#include <iostream>
#include <string>

#include "core/theme.hpp"
#include "screens/ca_graph/ca_graph_screen.hpp"
#include "support/isolated_settings.hpp"

namespace {

int g_failures = 0;

void check(bool cond, const std::string& msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    ++g_failures;
  }
}

using namespace rp::dashboard::agents;

knowledge::Note record(const std::string& id, const std::string& title, int hops = -1) {
  knowledge::Note n;
  n.id = id;
  n.title = title;
  n.body = title + " body";
  n.node_type = "note";
  n.path = id + ".md";
  n.hops = hops;
  return n;
}

}  // namespace

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);

  CaGraphScreen screen(nullptr);
  check(screen.descriptor().id == "ca-graph", "screen id is ca-graph");
  check(screen.descriptor().group == "Agents", "screen sits in the Agents group");
  screen.attach(rp::dashboard::ScreenContext{});
  screen.on_activated({"ca-graph", {{"mode", "semantic"}, {"depth", "2"}}});

  CaGraphWidget* w = screen.graph_widget();
  w->resize(1100, 720);
  w->show();
  app.processEvents();
  check(w->search_mode() == knowledge::SearchMode::kSemantic, "mode param selects semantic");
  check(w->depth_spin()->value() == 2, "depth param");
  check(w->graph_view()->node_items() == 0, "no graph before a note is chosen");

  auto scored = record("a", "Sparse gradients");
  scored.has_score = true;
  scored.score = 0.42;
  w->show_results({scored, record("b", "RMSProp")});
  check(w->result_tree()->topLevelItemCount() == 2, "results listed");
  check(w->result_tree()->topLevelItem(0)->text(2) == "0.42", "score column");
  check(!w->result_tree()->isColumnHidden(2), "score column shown for search hits");

  w->result_tree()->setCurrentItem(w->result_tree()->topLevelItem(0));
  app.processEvents();
  check(w->current_id() == "a", "selecting a row selects the note");
  check(w->detail_title()->text() == "Sparse gradients", "detail title");
  check(w->detail_body()->toPlainText() == "Sparse gradients body", "detail body");

  knowledge::Graph graph;
  graph.node_id = "a";
  graph.depth = 2;
  graph.nodes = {record("a", "Sparse gradients", 0), record("b", "RMSProp", 1), record("d", "Adam", 1)};
  graph.edges = {{"e1", "a", "Sparse gradients", "b", "RMSProp", "related", 1.0},
                 {"e2", "a", "Sparse gradients", "d", "Adam", "CONCERNS", 1.0}};
  graph.hyperedges = {{"h1", "pair", {"a", "b"}}};
  graph.total_nodes = 3;
  graph.node_limit = 200;
  w->show_graph(graph);
  app.processEvents();
  MemoryGraphView* view = w->graph_view();
  check(view->node_items() == 3, "three nodes drawn");
  check(view->edge_items() == 2, "two edges drawn");
  check(w->graph_summary()->text().contains("hyperedges"), "hyperedges mentioned");

  const QPoint at = view->mapFromScene(view->node_position("b"));
  QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, at);
  app.processEvents();
  check(w->current_id() == "b" && view->selected() == "b", "clicking a node selects it");
  check(w->detail_title()->text() == "RMSProp", "detail from the graph node");

  w->setProperty("theme_id", QStringLiteral("parchment"));
  w->setStyleSheet(QStringLiteral("QWidget{}"));
  app.processEvents();
  check(view->backgroundBrush().color() ==
            QColor(QString::fromLatin1(rp::dashboard::palette_for("parchment").bg_input)),
        "graph background follows the theme");

  w->show_results({});
  check(w->status_strip()->state() == rp::dashboard::common::ScreenStatusStrip::State::Empty, "empty state");

  const auto cmds = screen.commands();
  check(cmds.size() == 2 && cmds[1].id == "ca-graph.graph", "palette commands");

  if (g_failures == 0) {
    std::cout << "ca_graph_gui_smoke_test: all tests passed\n";
    return 0;
  }
  std::cerr << "ca_graph_gui_smoke_test: " << g_failures << " failure(s)\n";
  return 1;
}
