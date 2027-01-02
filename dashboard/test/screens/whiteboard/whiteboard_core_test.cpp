// Qt-free ctest for the Whiteboard core. Ports Second-Mind
// frontend/src/whiteboard/{board,layout,relations,cardOpen,noteCard}.test.ts
// and the non-tldraw cases in WhiteboardSurface.test.tsx.

#include <cstdlib>
#include <iostream>
#include <map>
#include <string>
#include <vector>

#include "screens/whiteboard/whiteboard_core.hpp"

using namespace rp::dashboard::whiteboard;

namespace {

void expect(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    std::exit(1);
  }
}

NoteRecord note(const std::string& id, const std::string& title = "Note") {
  NoteRecord n;
  n.id = id;
  n.title = title;
  return n;
}

}  // namespace

int main() {
  // board.ts
  expect(card_preview("one two three four five six seven eight nine ten") ==
             "one two three four five six seven eight nine ten",
         "short preview is the whole body");
  {
    std::string long_body;
    for (int i = 0; i < 80; ++i) long_body += "word ";
    const std::string preview = card_preview(long_body);
    int lines = 1;
    for (char c : preview)
      if (c == '\n') ++lines;
    expect(lines == 2, "preview is two lines at most");
    expect(preview.find("  ") == std::string::npos, "preview collapses whitespace");
  }
  expect(card_preview("  \n  ").empty(), "empty body has empty preview");
  expect(std::string(kDefaultRelation) == "related", "default relation is related");

  const std::string uuid = "01234567-89ab-cdef-0123-456789abcdef";
  expect(board_window_name(uuid) == "whiteboard-" + uuid, "window name");
  expect(board_window_name(uuid).size() <= 48, "window name fits 48");
  expect(board_window_name("board-one") == "whiteboard-board-one", "detached window name");
  expect(board_id_from_label("detached-whiteboard-abc") == "abc", "label id");
  expect(!board_id_from_label("detached-whiteboard-"), "empty id after prefix");
  expect(!board_id_from_label("detached-whiteboard"), "prefix without dash-id");
  expect(!board_id_from_label("detached-calendar"), "other detached window");
  {
    const std::string long_id(60, 'x');
    expect(board_window_name(long_id).size() == 48, "long board id truncates to 48");
    expect(board_window_name(long_id).rfind("whiteboard-", 0) == 0, "truncated name keeps prefix");
  }

  // relations.ts
  expect(relation_field(RelationKind::Related) == "related", "related field");
  expect(relation_field(RelationKind::Concerns) == "concerns", "concerns field");
  expect(relation_field(RelationKind::MightUnblock) == "might_unblock", "might_unblock field");
  expect(relation_label(RelationKind::MightUnblock) == "Might unblock", "might unblock label");
  expect(is_relation_kind("concerns") && !is_relation_kind("PURSUES"), "kind check");
  expect(arrow_style_for(RelationKind::Related).dash == "dotted", "related is dotted");
  expect(arrow_style_for(RelationKind::Related).color == "grey", "related is grey");
  expect(arrow_style_for(RelationKind::Concerns).dash == "solid", "concerns is solid");
  expect(arrow_style_for(RelationKind::MightUnblock).size == "m", "might_unblock size");
  expect(add_relation({"a"}, "b") == std::vector<std::string>({"a", "b"}), "add relation");
  expect(add_relation({"a"}, "a") == std::vector<std::string>({"a"}), "add is idempotent");
  expect(remove_relation({"a", "b"}, "a") == std::vector<std::string>({"b"}), "remove relation");

  {
    std::map<std::string, ArrowRecord> before{{"s1", {"a", "b", RelationKind::Related}}};
    std::map<std::string, ArrowRecord> after{{"s2", {"a", "c", RelationKind::Concerns}}};
    const ArrowDiff diff = relation_diff(before, after);
    expect(diff.added.size() == 1 && diff.added[0].to == "c", "diff added");
    expect(diff.removed.size() == 1 && diff.removed[0].to == "b", "diff removed");
  }
  {
    std::vector<NoteCardData> cards{{"a", "", "s:a"}, {"b", "", "s:b"}, {"a", "eq", "s:a2"}};
    std::map<std::string, NoteRecord> notes;
    notes["a"] = note("a");
    notes["a"].related = {"b", "gone"};
    notes["b"] = note("b");
    notes["b"].might_unblock = {"a"};
    const auto records = board_relations(cards, notes);
    bool has_related = false, has_unblock = false, has_gone = false;
    for (const auto& r : records) {
      if (r.from == "a" && r.to == "b" && r.kind == RelationKind::Related) has_related = true;
      if (r.from == "b" && r.to == "a" && r.kind == RelationKind::MightUnblock) has_unblock = true;
      if (r.to == "gone") has_gone = true;
    }
    expect(has_related && has_unblock && !has_gone, "board_relations keeps on-board ends");
  }
  {
    NoteSummary board{"x", "T", "T.md", {"Whiteboard", "Project"}};
    NoteSummary other{"x", "T", "T.md", {"Project"}};
    expect(is_board_note(board) && !is_board_note(other), "Whiteboard supertag");
  }

  // cardOpen.ts
  expect(card_supertag({"Research", "Paper"}) == "Paper", "Paper wins");
  expect(card_supertag({"Concept", "Research"}) == "Concept", "first otherwise");
  expect(card_supertag({}).empty(), "empty tags");
  {
    CardOpenSource paper{"p1", "Attention", "Paper", ""};
    const auto t = card_open_target(paper);
    expect(t.reader && t.id == "p1", "paper opens reader");
    CardOpenSource idea{"n1", "Idea", "Concept", ""};
    const auto e = card_open_target(idea);
    expect(!e.reader && e.id == "n1", "note opens editor");
    CardOpenSource anchored{"p1", "Attention", "Paper", "hl-3"};
    expect(card_open_target(anchored).block == "hl-3", "usable anchor");
    CardOpenSource bad{"n1", "Idea", "", "not a slug"};
    expect(card_open_target(bad).block.empty(), "unusable anchor dropped");
    expect(resolve_open_target(paper, false).reader == false, "paper without PDF goes to editor");
    expect(resolve_open_target(paper, true).reader, "paper with PDF stays reader");
    expect(open_title("Paper") == "Open PDF" && open_title("Concept") == "Open note", "open title");
    expect(navigation_screen(t) == "library", "reader -> library");
    expect(navigation_screen(e) == "editor", "note -> editor");
  }

  // noteCard.tsx
  {
    const NoteCard card = make_note_card("n", "T", "", "hi", "", 10, 20, "shape:test");
    expect(card.id == "shape:test" && card.x == 10 && card.y == 20, "card pose");
    expect(card.w == kNoteCardWidth && card.h == kNoteCardHeight, "card size");
    const auto tiny = resize_note_card(264, 116, 0.1, 0.1);
    expect(tiny.first == kNoteCardMinWidth && tiny.second == kNoteCardMinHeight, "resize floor");
    const auto big = resize_note_card(200, 100, 2, 2);
    expect(big.first == 400 && big.second == 200, "resize scale");
  }

  // layout.ts
  {
    std::vector<std::string> saved;
    LayoutSaver saver([&](const std::string& s) { saved.push_back(s); }, 50);
    saver.schedule("1");
    saver.schedule("2");
    saver.schedule("3");
    saver.advance(50);
    expect(saved == std::vector<std::string>({"3"}), "coalesce");
    saved.clear();
    saver.schedule("1");
    saver.flush();
    saver.advance(50);
    expect(saved == std::vector<std::string>({"1"}), "flush writes once");
    saved.clear();
    saver.schedule("1");
    saver.dispose();
    saver.advance(50);
    expect(saved.empty(), "dispose cancels");
    saver.flush();
    expect(saved.empty(), "flush of nothing");
  }

  // BoardCanvas (WhiteboardSurface.test.tsx without tldraw)
  {
    const std::string a = "22222222-2222-2222-2222-222222222222";
    const std::string b = "33333333-3333-3333-3333-333333333333";
    BoardCanvas canvas;
    NoteRecord na = note(a, "A");
    na.related = {b};
    NoteRecord nb = note(b, "B");
    canvas.add_card(na, 0, 0, "", "", "shape:a");
    canvas.add_card(nb, 100, 0, "", "", "shape:b");
    std::map<std::string, NoteRecord> notes{{a, na}, {b, nb}};
    const auto created = canvas.render_graph_arrows(notes);
    expect(canvas.shape_count() == 3, "two cards plus one graph arrow");
    expect(created.size() == 1 && created[0].from == a && created[0].kind == RelationKind::Related,
           "renders existing related");

    BoardCanvas drawn;
    drawn.add_card(note(a), 0, 0, "", "", "shape:a");
    drawn.add_card(note(b), 100, 0, "", "", "shape:b");
    auto previous = drawn.arrows_on_canvas();
    drawn.kind = RelationKind::Concerns;
    drawn.draw_arrow("shape:arrow", "shape:a", "shape:b", drawn.kind);
    auto writes = drawn.apply_user_change(previous);
    expect(writes.size() == 1 && writes[0].add && writes[0].kind == RelationKind::Concerns &&
               writes[0].target == b,
           "drawing writes the selected relation");

    previous = drawn.arrows_on_canvas();
    drawn.delete_shapes({"shape:arrow"});
    writes = drawn.apply_user_change(previous);
    expect(writes.size() == 1 && !writes[0].add, "arrow-only delete removes the relation");

    previous = drawn.arrows_on_canvas();
    drawn.draw_arrow("shape:arrow2", "shape:a", "shape:b", RelationKind::Related);
    drawn.apply_user_change(previous);
    previous = drawn.arrows_on_canvas();
    drawn.delete_shapes({"shape:b"});
    writes = drawn.apply_user_change(previous);
    expect(writes.empty(), "deleting a card does not write a relation remove");

    BoardCanvas paper;
    NoteRecord research = note(a, "Attention");
    research.supertags = {"Research", "Paper"};
    const NoteCard card = paper.add_card(research, 0, 0, "", "", "shape:a");
    expect(card.supertag == "Paper", "Paper wins even when not first");
  }

  {
    Snapshot snap;
    snap.cards.push_back(make_note_card("n", "T", "Concept", "hi", "", 12, 24, "shape:a"));
    const std::string text = dump_snapshot(snap);
    Snapshot back;
    std::string err;
    expect(parse_snapshot_text(text, &back, &err) && back.cards.size() == 1 &&
               back.cards[0].x == 12,
           "snapshot round-trip");
    expect(!parse_snapshot_text("not json", &back, &err) && err.find("JSON") != std::string::npos,
           "layout must be JSON");
    expect(boards_path() == "/ca/whiteboard", "boards path");
    expect(layout_path("b1") == "/ca/whiteboard/b1/layout", "layout path");
    expect(search_path("a b") == "/ca/whiteboard/search?query=a+b", "search query encoding");
    expect(note_anchors_path("n1") == "/ca/whiteboard/notes/n1/anchors", "anchors path");
  }

  {
    rp::dashboard::json_lite::Value root;
    expect(rp::dashboard::json_lite::parse(
               R"({"anchors":[{"slug":"claim","excerpt":"Claim excerpt"},{"slug":"eq","excerpt":"E=mc^2"}]})",
               root),
           "anchors json");
    std::vector<std::pair<std::string, std::string>> anchors;
    expect(parse_anchors_reply(root, anchors) && anchors.size() == 2, "parse anchors reply");
    expect(anchors[0].first == "claim" && anchors[1].first == "eq", "anchor slugs");
    expect(drop_needs_anchor_pick(anchors), "anchors require a pick");
    expect(!drop_needs_anchor_pick({}), "no anchors skip the pick");
    expect(resolve_drop_anchor(anchors, "") == "", "none stores empty slug");
    expect(resolve_drop_anchor(anchors, "eq") == "eq", "chosen slug is kept");
    expect(resolve_drop_anchor(anchors, "missing") == "", "unknown slug is not stored");
    expect(resolve_drop_anchor(anchors, "") != anchors.front().first, "does not auto-pick first");

    NoteRecord idea = note("n-drop", "Idea");
    idea.body = "full body of the idea";
    idea.anchors = anchors;
    BoardCanvas dropped;
    const std::string chosen = resolve_drop_anchor(idea.anchors, "eq");
    const NoteCard anchored =
        dropped.add_card(idea, 8, 9, chosen, excerpt_for_anchor(idea.anchors, chosen), "shape:eq");
    expect(anchored.anchor == "eq", "dropped card stores the chosen anchor");
    expect(anchored.preview == "E=mc^2", "anchored drop uses the excerpt");
    const NoteCard none = dropped.add_card(idea, 1, 2, resolve_drop_anchor(idea.anchors, ""),
                                           card_preview(idea.body), "shape:none");
    expect(none.anchor.empty(), "none leaves the card unanchored");
    expect(none.preview == card_preview(idea.body), "unanchored drop keeps the body preview");
    Snapshot snap = dropped.snapshot();
    Snapshot back;
    expect(parse_snapshot_text(dump_snapshot(snap), &back, nullptr) && back.cards.size() == 2 &&
               back.cards[0].anchor == "eq" && back.cards[1].anchor.empty(),
           "chosen anchor survives layout round-trip");
  }

  std::cout << "whiteboard_core_test OK\n";
  return 0;
}
