// Offscreen smoke test for the ca-graph screen. No server: replies are fed in.

#include <QApplication>
#include <QTest>

#include <iostream>
#include <string>

#include "core/theme.hpp"
#include "screens/ca_graph/ca_graph_screen.hpp"
#include "screens/ca_tasks/fake_control.hpp"
#include "support/isolated_settings.hpp"

#include <QElapsedTimer>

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

  // Search hits omit the note body; opening one fetches the note instead of
  // treating the empty hit as a successful load.
  {
    rp::dashboard::test::FakeControl control;
    control.reply("GET /ca/knowledge/notes/hit-1", 200,
                  R"({"id":"hit-1","title":"Hit","path":"hit.md","body":"Fetched body","node_type":"note"})");
    control.reply("GET /ca/knowledge/graph?node_id=hit-1&depth=2", 200,
                  R"({"node_id":"hit-1","depth":2,"nodes":[],"edges":[],"total_nodes":0,"node_limit":200,"truncated":false})");
    CaGraphScreen fetch_screen(nullptr);
    fetch_screen.attach(rp::dashboard::ScreenContext{});
    CaGraphWidget* fw = fetch_screen.graph_widget();
    fw->set_api(control.make_client(fw));
    fw->resize(1100, 720);
    fw->show();
    knowledge::Note hit;
    hit.id = "hit-1";
    hit.title = "Hit";
    hit.path = "hit.md";
    fw->show_results({hit});
    fw->result_tree()->setCurrentItem(fw->result_tree()->topLevelItem(0));
    QElapsedTimer clock;
    clock.start();
    while (fw->detail_body()->toPlainText() != "Fetched body" && clock.elapsed() < 3000) {
      app.processEvents(QEventLoop::AllEvents, 20);
    }
    check(control.count("GET", "/ca/knowledge/notes/hit-1") >= 1, "a hit without a body fetches the note");
    check(fw->detail_body()->toPlainText() == "Fetched body", "fetched note body is shown");
    check(fw->detail_body()->toPlainText() != QString(), "an empty hit is not treated as a loaded note");
  }

  // A slow graph reply for note A must not replace the graph after the user selected note B.
  {
    rp::dashboard::test::FakeControl control;
    control.reply("GET /ca/knowledge/graph?node_id=note-a&depth=1", 200,
                  R"({"node_id":"note-a","depth":1,"nodes":[{"id":"note-a","title":"A","path":"a.md","body":"A body","node_type":"note"}],"edges":[],"total_nodes":1,"node_limit":200,"truncated":false})");
    control.reply("GET /ca/knowledge/graph?node_id=note-b&depth=1", 200,
                  R"({"node_id":"note-b","depth":1,"nodes":[{"id":"note-b","title":"B","path":"b.md","body":"B body","node_type":"note"},{"id":"note-c","title":"C","path":"c.md","body":"C body","node_type":"note"}],"edges":[],"total_nodes":2,"node_limit":200,"truncated":false})");
    control.delay("GET /ca/knowledge/graph?node_id=note-a&depth=1", 400);
    CaGraphScreen stale_screen(nullptr);
    stale_screen.attach(rp::dashboard::ScreenContext{});
    CaGraphWidget* sw = stale_screen.graph_widget();
    sw->set_api(control.make_client(sw));
    sw->resize(1100, 720);
    sw->show();
    sw->show_results({record("note-a", "A"), record("note-b", "B")});
    sw->select_note(QStringLiteral("note-a"));
    QElapsedTimer clock;
    clock.start();
    while (control.count("GET", "/ca/knowledge/graph?node_id=note-a&depth=1") < 1 && clock.elapsed() < 3000) {
      app.processEvents(QEventLoop::AllEvents, 20);
    }
    check(control.count("GET", "/ca/knowledge/graph?node_id=note-a&depth=1") >= 1, "note A graph GET is out");
    sw->select_note(QStringLiteral("note-b"));
    clock.restart();
    while (sw->graph_view()->node_items() != 2 && clock.elapsed() < 3000) {
      app.processEvents(QEventLoop::AllEvents, 20);
    }
    check(sw->current_id() == "note-b", "note B is selected");
    check(sw->graph_view()->node_items() == 2, "note B's graph is shown");
    {
      QElapsedTimer settle;
      settle.start();
      while (settle.elapsed() < 600) app.processEvents(QEventLoop::AllEvents, 20);
    }
    control.delay("GET /ca/knowledge/graph?node_id=note-a&depth=1", 0);
    check(sw->graph_view()->node_items() == 2, "a late graph reply for note A is dropped");
    check(sw->graph_summary()->text().contains("2"), "the summary still describes note B");

    // A failed GET for the current note keeps the last graph.
    control.reply("GET /ca/knowledge/graph?node_id=note-b&depth=1", 500, R"({"error":"boom"})");
    sw->load_graph();
    clock.restart();
    while (sw->status_strip()->state() != rp::dashboard::common::ScreenStatusStrip::State::Error &&
           clock.elapsed() < 3000) {
      app.processEvents(QEventLoop::AllEvents, 20);
    }
    check(sw->graph_view()->node_items() == 2, "a failed graph GET keeps the last graph");
  }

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
