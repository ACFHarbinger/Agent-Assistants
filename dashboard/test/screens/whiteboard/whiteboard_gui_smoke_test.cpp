// Offscreen GUI smoke for the Whiteboard screen. Ports the picker, card, and
// relation cases of Second-Mind WhiteboardSurface.test.tsx onto QGraphicsView.

#include <QApplication>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QRadioButton>

#include <iostream>
#include <map>
#include <string>

#include "support/isolated_settings.hpp"
#include "screens/whiteboard/register.hpp"
#include "screens/whiteboard/whiteboard_canvas.hpp"
#include "screens/whiteboard/whiteboard_screen.hpp"

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);

  auto screen = rp::dashboard::whiteboard::create_whiteboard_screen();
  int failures = 0;
  auto check = [&](bool cond, const char* msg) {
    if (!cond) {
      std::cerr << "GUI SMOKE FAIL: " << msg << "\n";
      ++failures;
    }
  };
  check(screen->descriptor().id == "whiteboard", "descriptor id");
  check(std::string(screen->descriptor().group) == "Agents", "nav group");
  check(screen->widget() != nullptr, "widget exists");

  using namespace rp::dashboard::whiteboard;
  WhiteboardWidget widget;
  widget.resize(1100, 700);
  widget.show();

  widget.set_boards({{"b1", "Morning Board", "Boards/Morning Board.md", {"Whiteboard"}},
                     {"b2", "Reading Board", "Boards/Reading Board.md", {"Whiteboard"}}});
  check(widget.picker_count() == 2, "picker lists boards");

  NoteRecord board;
  board.id = "b1";
  board.title = "Morning Board";
  board.supertags = {"Whiteboard"};

  NoteRecord a;
  a.id = "n-a";
  a.title = "Claim";
  a.body = "the body of the claim";
  NoteRecord paper;
  paper.id = "n-p";
  paper.title = "Attention";
  paper.supertags = {"Research", "Paper"};
  paper.paper_path = "papers/attention.pdf";

  BoardCanvas canvas;
  canvas.add_card(a, 40, 40, "", "", "shape:a");
  canvas.add_card(paper, 360, 40, "hl-1", "excerpt", "shape:p");
  widget.show_board(board, canvas.snapshot(), {{a.id, a}, {paper.id, paper}});
  check(widget.view() != nullptr && widget.view()->card_items() == 2, "two note cards on the canvas");
  check(widget.board_page() && widget.board_page()->isVisible(), "board page is shown");

  auto* title = widget.findChild<QLabel*>(QStringLiteral("wb-title"));
  check(title && title->text() == QStringLiteral("Morning Board"), "board title");

  widget.set_relation_kind(RelationKind::Concerns);
  check(widget.relation_kind() == RelationKind::Concerns, "concerns radio");
  widget.simulate_arrow("shape:a", "shape:p");
  check(widget.model().arrows().size() == 1, "drawn arrow is on the canvas");
  check(widget.model().arrows()[0].kind == RelationKind::Concerns, "arrow uses the selected kind");

  widget.simulate_title_open("shape:p");
  check(widget.last_open().reader && widget.last_open().id == "n-p", "paper card opens the reader");
  widget.simulate_title_open("shape:a");
  check(!widget.last_open().reader && widget.last_open().id == "n-a", "note card opens the editor");

  widget.set_hits({{"n-x", "Extra", "Notes/Extra.md", 1.0}});
  auto* hits = widget.findChild<QListWidget*>(QStringLiteral("wb-hits"));
  check(hits && hits->count() == 1, "palette lists search hits");

  bool saw_export = false;
  for (auto* btn : widget.findChildren<QPushButton*>()) {
    if (btn->text() == QStringLiteral("Export SVG")) {
      btn->click();
      saw_export = true;
    }
  }
  check(saw_export && widget.status_text() == "The export failed.",
        "export without a renderer reports failure");

  if (failures == 0) std::cout << "whiteboard_gui_smoke_test OK\n";
  return failures == 0 ? 0 : 1;
}
