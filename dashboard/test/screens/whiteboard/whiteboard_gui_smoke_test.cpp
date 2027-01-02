// Offscreen GUI smoke for the Whiteboard screen. Ports the picker, card, and
// relation cases of Second-Mind WhiteboardSurface.test.tsx onto QGraphicsView.

#include <QApplication>
#include <QElapsedTimer>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QRadioButton>
#include <QWidget>

#include <iostream>
#include <map>
#include <string>

#include "support/isolated_settings.hpp"
#include "screens/ca_tasks/fake_control.hpp"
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

  widget.open_detached_board("b1");
  QWidget* detached = widget.detached_board_window("b1");
  check(detached != nullptr, "detached board window opens");
  check(detached && detached->objectName() == QStringLiteral("whiteboard-b1"),
        "detached window is named with board_window_name");
  check(detached && detached->isVisible(), "detached window is shown offscreen");
  check(widget.detached_window_count() == 1, "one detached board window");
  auto* detached_inner = detached ? detached->findChild<WhiteboardWidget*>() : nullptr;
  check(detached_inner && detached_inner->board_page() && detached_inner->board_page()->isVisible(),
        "detached window shows the board page");
  auto* detached_title =
      detached_inner ? detached_inner->findChild<QLabel*>(QStringLiteral("wb-title")) : nullptr;
  check(detached_title && detached_title->text() == QStringLiteral("Morning Board"),
        "detached window shows the board title");
  widget.open_detached_board("b1");
  check(widget.detached_window_count() == 1, "reopening focuses the same window");
  if (detached) detached->close();
  QApplication::processEvents();
  check(widget.detached_board_window("b1") == nullptr, "closing the window drops the handle");
  check(widget.picker_count() == 2, "closing the window does not delete the board");
  check(widget.detached_window_count() == 0, "no detached windows remain");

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
  widget.open_detached_board("b1");
  QWidget* copied = widget.detached_board_window("b1");
  auto* copied_inner = copied ? copied->findChild<WhiteboardWidget*>() : nullptr;
  check(copied_inner && copied_inner->model().cards().size() == 2,
        "detached window copies the open board cards");
  QApplication::processEvents();
  check(copied_inner && copied_inner->model().cards().size() == 2,
        "detached window keeps the copied cards");
  if (copied) copied->close();
  QApplication::processEvents();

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

  const QByteArray svg = widget.render_export(QStringLiteral("svg"));
  const QByteArray png = widget.render_export(QStringLiteral("png"));
  check(svg.contains("<svg") && svg.contains("Claim") && svg.contains("<path"),
        "SVG export contains the scene and its relation");
  check(png.startsWith("\x89PNG") && png.size() > 100, "PNG export contains an encoded image");

  bool saw_export = false;
  for (auto* btn : widget.findChildren<QPushButton*>()) {
    if (btn->text() == QStringLiteral("Export SVG")) {
      btn->click();
      saw_export = true;
    }
  }
  check(saw_export && widget.status_text().rfind("Rendered SVG", 0) == 0,
        "export action renders the scene");
  widget.model().add_card(a, 6000, 6000, "", "", "shape:far");
  widget.view()->rebuild();
  const QImage large_png = QImage::fromData(widget.render_export(QStringLiteral("png")));
  check(!large_png.isNull() && large_png.width() <= 4096 && large_png.height() <= 4096 &&
            (large_png.width() == 4096 || large_png.height() == 4096),
        "large boards scale into the PNG bounds");

  NoteRecord anchored_note;
  anchored_note.id = "n-drop";
  anchored_note.title = "Anchored";
  anchored_note.body = "body of the anchored note";
  anchored_note.anchors = {{"claim", "Claim excerpt"}, {"eq", "E=mc^2"}};
  widget.show_board(board, canvas.snapshot(),
                    {{a.id, a}, {paper.id, paper}, {anchored_note.id, anchored_note}});
  widget.set_drop_anchor_choice(std::string("eq"));
  widget.simulate_drop({"n-drop", "Anchored", "Notes/Anchored.md", 1.0}, 80, 200);
  bool stored_eq = false;
  for (const auto& card : widget.model().cards()) {
    if (card.note_id == "n-drop" && card.anchor == "eq") stored_eq = true;
  }
  check(stored_eq, "drop stores the chosen anchor slug");
  widget.set_drop_anchor_choice(std::string());
  widget.simulate_drop({"n-a", "Claim", "Notes/Claim.md", 1.0}, 90, 220);
  bool claim_plain = false;
  for (const auto& card : widget.model().cards()) {
    if (card.note_id == "n-a" && card.anchor.empty() && card.x == 90) claim_plain = true;
  }
  check(claim_plain, "drop of a note with no anchors stays unanchored");

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  rp::dashboard::test::FakeControl control;
  control.reply("POST /ca/whiteboard/b1/export", 200,
                R"({"path":"exports/Morning-Board.svg"})");
  WhiteboardWidget connected;
  connected.set_api(control.make_client(&connected));
  connected.show_board(board, canvas.snapshot());
  if (auto* button = connected.findChild<QPushButton*>(QStringLiteral("wb-export-svg"))) {
    button->click();
  }
  QElapsedTimer wait;
  wait.start();
  while (connected.status_text().rfind("Exported SVG", 0) != 0 && wait.elapsed() < 5000) {
    QApplication::processEvents(QEventLoop::AllEvents, 20);
  }
  bool posted_svg = false;
  for (const auto& seen : control.seen()) {
    if (seen.method != "POST" || seen.target != "/ca/whiteboard/b1/export") continue;
    const auto doc = QJsonDocument::fromJson(seen.body);
    const auto object = doc.object();
    const QByteArray decoded = QByteArray::fromBase64(
        object.value(QStringLiteral("data")).toString().toLatin1());
    posted_svg = object.value(QStringLiteral("format")).toString() == "svg" &&
                 decoded.contains("<svg") && decoded.contains("Claim");
  }
  check(posted_svg && connected.status_text().find("exports/Morning-Board.svg") != std::string::npos,
        "export posts real base64 SVG bytes and shows the saved path");

  control.reply("GET /ca/whiteboard/b1", 200,
                R"({"id":"b1","title":"Morning Board","supertags":["Whiteboard"]})");
  control.reply("GET /ca/whiteboard/b1/layout", 200, R"({"layout":null})");
  control.reply("PUT /ca/whiteboard/b1/layout", 200, R"({"ok":true})");
  control.reply("GET /ca/whiteboard/notes/n-a", 200,
                R"({"id":"n-a","title":"Claim","body":"the body of the claim"})");
  control.reply("GET /ca/whiteboard/notes/n-a/anchors", 200, R"({"anchors":[]})");
  WhiteboardWidget saver;
  saver.set_api(control.make_client(&saver));
  saver.set_boards({{"b1", "Morning Board", "Boards/Morning Board.md", {"Whiteboard"}}});
  saver.show_board(board, canvas.snapshot(), {{a.id, a}, {paper.id, paper}});
  saver.open_detached_board("b1");
  QWidget* save_window = saver.detached_board_window("b1");
  auto* save_inner = save_window ? save_window->findChild<WhiteboardWidget*>() : nullptr;
  check(save_inner != nullptr, "connected detached window has an inner board");
  QElapsedTimer layout_wait;
  layout_wait.start();
  while (layout_wait.elapsed() < 500) {
    QApplication::processEvents(QEventLoop::AllEvents, 20);
  }
  check(save_inner && save_inner->model().cards().size() == 2,
        "connected detached window keeps the copied cards after layout load");
  if (save_inner) {
    save_inner->set_drop_anchor_choice(std::string());
    save_inner->simulate_drop({"n-a", "Claim", "Notes/Claim.md", 1.0}, 12, 18);
    QElapsedTimer drop_wait;
    drop_wait.start();
    while (save_inner->model().cards().size() < 3 && drop_wait.elapsed() < 5000) {
      QApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    check(save_inner->model().cards().size() >= 3, "connected drop adds a card before close");
  }
  if (save_window) save_window->close();
  QApplication::processEvents();
  QElapsedTimer save_wait;
  save_wait.start();
  bool put_layout = false;
  while (!put_layout && save_wait.elapsed() < 5000) {
    QApplication::processEvents(QEventLoop::AllEvents, 20);
    for (const auto& seen : control.seen()) {
      if (seen.method == "PUT" && seen.target == "/ca/whiteboard/b1/layout") put_layout = true;
    }
  }
  check(put_layout, "closing a detached window flushes the pending layout");

  control.delay("GET /ca/whiteboard/notes/n-a", 400);
  control.delay("GET /ca/whiteboard/notes/n-a/anchors", 400);
  WhiteboardWidget late_drop;
  late_drop.set_api(control.make_client(&late_drop));
  late_drop.show_board(board, canvas.snapshot(), {{a.id, a}, {paper.id, paper}});
  late_drop.open_detached_board("b1");
  QWidget* late_window = late_drop.detached_board_window("b1");
  auto* late_inner = late_window ? late_window->findChild<WhiteboardWidget*>() : nullptr;
  check(late_inner != nullptr, "late-drop detached window has an inner board");
  if (late_inner) {
    late_inner->set_drop_anchor_choice(std::string());
    late_inner->simulate_drop({"n-a", "Claim", "Notes/Claim.md", 1.0}, 12, 18);
  }
  if (late_window) late_window->close();
  QElapsedTimer late_wait;
  late_wait.start();
  while (late_wait.elapsed() < 1200) {
    QApplication::processEvents(QEventLoop::AllEvents, 20);
  }
  check(late_drop.detached_board_window("b1") == nullptr,
        "closing during a late drop does not crash");

  control.delay("GET /ca/whiteboard/notes/n-a", 0);
  control.delay("GET /ca/whiteboard/notes/n-a/anchors", 0);
  control.reply("PUT /ca/whiteboard/b1/layout", 500, R"({"error":"nope"})");
  control.delay("PUT /ca/whiteboard/b1/layout", 400);
  WhiteboardWidget late_put;
  late_put.set_api(control.make_client(&late_put));
  late_put.show_board(board, canvas.snapshot(), {{a.id, a}, {paper.id, paper}});
  late_put.open_detached_board("b1");
  QWidget* put_window = late_put.detached_board_window("b1");
  auto* put_inner = put_window ? put_window->findChild<WhiteboardWidget*>() : nullptr;
  check(put_inner != nullptr, "late-put detached window has an inner board");
  if (put_inner) {
    put_inner->set_drop_anchor_choice(std::string());
    put_inner->simulate_drop({"n-a", "Claim", "Notes/Claim.md", 1.0}, 14, 20);
    QElapsedTimer put_drop_wait;
    put_drop_wait.start();
    while (put_inner->model().cards().size() < 3 && put_drop_wait.elapsed() < 5000) {
      QApplication::processEvents(QEventLoop::AllEvents, 20);
    }
  }
  if (put_window) put_window->close();
  QElapsedTimer put_wait;
  put_wait.start();
  while (put_wait.elapsed() < 1200) {
    QApplication::processEvents(QEventLoop::AllEvents, 20);
  }
  check(late_put.detached_board_window("b1") == nullptr,
        "closing before a failed layout PUT returns does not crash");

  control.delay("GET /ca/whiteboard/b1", 400);
  control.delay("GET /ca/whiteboard/b1/layout", 400);
  WhiteboardWidget late_open;
  late_open.set_api(control.make_client(&late_open));
  late_open.set_boards({{"b1", "Morning Board", "Boards/Morning Board.md", {"Whiteboard"}}});
  late_open.open_detached_board("b1");
  QWidget* open_window = late_open.detached_board_window("b1");
  check(open_window != nullptr, "late-open detached window exists");
  if (open_window) open_window->close();
  QElapsedTimer open_wait;
  open_wait.start();
  while (open_wait.elapsed() < 1200) {
    QApplication::processEvents(QEventLoop::AllEvents, 20);
  }
  check(late_open.detached_board_window("b1") == nullptr,
        "closing while the board load is in flight does not crash");
#endif

  if (failures == 0) std::cout << "whiteboard_gui_smoke_test OK\n";
  return failures == 0 ? 0 : 1;
}
