#pragma once

// Qt-free core of the Whiteboard screen. Port of Second-Mind
// frontend/src/whiteboard/{board,layout,relations,cardOpen,noteCard}.ts
// plus the canvas snapshot that replaced tldraw.

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/json/json_lite.hpp"

namespace rp::dashboard::whiteboard {

inline constexpr const char* kScreenId = "whiteboard";
inline constexpr const char* kDefaultRelation = "related";
inline constexpr const char* kPaperSupertag = "Paper";
inline constexpr int kNoteCardWidth = 264;
inline constexpr int kNoteCardHeight = 116;
inline constexpr int kNoteCardMinWidth = 140;
inline constexpr int kNoteCardMinHeight = 72;
inline constexpr int kSaveDebounceMs = 500;
inline constexpr int kLayoutVersion = 1;

enum class RelationKind { Related, Concerns, MightUnblock };

struct ArrowStyle {
  std::string color;
  std::string size;
  std::string dash;
};

struct ArrowRecord {
  std::string from;
  std::string to;
  RelationKind kind = RelationKind::Related;
};

struct ArrowDiff {
  std::vector<ArrowRecord> added;
  std::vector<ArrowRecord> removed;
};

struct NoteCardData {
  std::string note_id;
  std::string anchor;
  std::string shape_id;
};

struct NoteCard {
  std::string id;
  std::string note_id;
  std::string title;
  std::string supertag;
  std::string preview;
  std::string anchor;
  double x = 0;
  double y = 0;
  double w = kNoteCardWidth;
  double h = kNoteCardHeight;
};

struct Arrow {
  std::string id;
  std::string from_note;
  std::string to_note;
  std::string from_shape;
  std::string to_shape;
  RelationKind kind = RelationKind::Related;
};

struct NoteRecord {
  std::string id;
  std::string title;
  std::string path;
  std::string body;
  std::string node_type = "note";
  std::vector<std::string> supertags;
  std::vector<std::string> links;
  std::vector<std::string> related;
  std::vector<std::string> concerns;
  std::vector<std::string> might_unblock;
  std::string paper_path;
  std::vector<std::pair<std::string, std::string>> anchors;  // slug, excerpt
};

struct NoteSummary {
  std::string id;
  std::string title;
  std::string path;
  std::vector<std::string> supertags;
};

struct NoteHit {
  std::string id;
  std::string title;
  std::string path;
  double score = 0;
};

struct CardOpenSource {
  std::string note_id;
  std::string title;
  std::string supertag;
  std::string anchor;
};

struct CardOpenTarget {
  bool reader = false;
  std::string id;  // paperId or noteId
  std::string title;
  std::string block;  // empty when unused
};

struct Snapshot {
  int version = kLayoutVersion;
  std::vector<NoteCard> cards;
  std::vector<Arrow> arrows;
};

struct RelationWrite {
  std::string note_id;
  RelationKind kind = RelationKind::Related;
  std::string target;
  bool add = true;
};

// board.ts
std::string card_preview(const std::string& body, int max_chars = 96);
std::string board_window_name(const std::string& board_id);
std::optional<std::string> board_id_from_label(const std::string& label);

// relations.ts
bool is_relation_kind(const std::string& value);
RelationKind relation_kind_from_string(const std::string& value);
std::string relation_kind_to_string(RelationKind kind);
std::string relation_label(RelationKind kind);
std::string relation_field(RelationKind kind);
ArrowStyle arrow_style_for(RelationKind kind);
std::vector<std::string> add_relation(const std::vector<std::string>& list, const std::string& target);
std::vector<std::string> remove_relation(const std::vector<std::string>& list,
                                         const std::string& target);
ArrowDiff relation_diff(const std::map<std::string, ArrowRecord>& previous,
                        const std::map<std::string, ArrowRecord>& current);
std::vector<std::string> notes_on_board(const std::vector<NoteCardData>& cards);
std::vector<ArrowRecord> board_relations(const std::vector<NoteCardData>& cards,
                                         const std::map<std::string, NoteRecord>& notes);
bool is_board_note(const NoteSummary& summary);

// cardOpen.ts
bool is_block_slug(const std::string& slug);
std::string card_supertag(const std::vector<std::string>& supertags);
CardOpenTarget card_open_target(const CardOpenSource& card);
CardOpenTarget resolve_open_target(const CardOpenSource& card, bool has_stored_pdf);
std::string open_title(const std::string& supertag);

// noteCard.tsx
NoteCard make_note_card(const std::string& note_id, const std::string& title,
                        const std::string& supertag, const std::string& preview,
                        const std::string& anchor, double x, double y,
                        const std::string& shape_id = "");
std::pair<int, int> resize_note_card(double width, double height, double scale_x, double scale_y);

// layout.ts — coalescing saver. Tests call advance(); the Qt screen uses QTimer.
class LayoutSaver {
 public:
  explicit LayoutSaver(std::function<void(const std::string&)> save, int delay_ms = kSaveDebounceMs);

  void schedule(std::string snapshot);
  void flush();
  void dispose();
  void advance(int elapsed_ms);

 private:
  void fire();
  std::function<void(const std::string&)> save_;
  int delay_ms_ = kSaveDebounceMs;
  std::optional<std::string> pending_;
  bool armed_ = false;
  int elapsed_ms_ = 0;
};

// Canvas snapshot (replaces tldraw JSON).
json_lite::Value snapshot_to_json(const Snapshot& snap);
bool parse_snapshot(const json_lite::Value& root, Snapshot* out, std::string* error = nullptr);
bool parse_snapshot_text(const std::string& text, Snapshot* out, std::string* error = nullptr);
std::string dump_snapshot(const Snapshot& snap);

class BoardCanvas {
 public:
  RelationKind kind = RelationKind::Related;
  bool applying = false;

  Snapshot snapshot() const;
  bool load_snapshot(const Snapshot& snap);
  const std::vector<NoteCard>& cards() const { return cards_; }
  const std::vector<Arrow>& arrows() const { return arrows_; }
  int shape_count() const { return static_cast<int>(cards_.size() + arrows_.size()); }

  NoteCard add_card(const NoteRecord& note, double x, double y, const std::string& anchor = "",
                    const std::string& excerpt = "", const std::string& shape_id = "");
  Arrow draw_arrow(const std::string& arrow_id, const std::string& from_shape,
                   const std::string& to_shape, RelationKind kind);
  void delete_shapes(const std::vector<std::string>& ids);
  void move_card(const std::string& shape_id, double x, double y);

  std::vector<NoteCardData> cards_on_canvas() const;
  std::map<std::string, ArrowRecord> arrows_on_canvas() const;
  std::vector<RelationWrite> apply_user_change(const std::map<std::string, ArrowRecord>& previous);
  std::vector<ArrowRecord> render_graph_arrows(const std::map<std::string, NoteRecord>& notes);

  const NoteCard* find_card(const std::string& shape_id) const;

 private:
  std::vector<NoteCard> cards_;
  std::vector<Arrow> arrows_;
};

// HTTP helpers for /ca/whiteboard.
std::string boards_path();
std::string board_path(const std::string& board_id);
std::string layout_path(const std::string& board_id);
std::string export_path(const std::string& board_id);
std::string search_path(const std::string& query);
std::string note_path(const std::string& note_id);
std::string note_anchors_path(const std::string& note_id);
std::string paper_path_route(const std::string& paper_id);

std::string create_board_body(const std::string& title);
std::string layout_body(const Snapshot& snap);
std::string patch_relations_body(const std::string& field, const std::vector<std::string>& ids);

bool parse_note(const json_lite::Value& root, NoteRecord& out);
bool parse_notes_list(const json_lite::Value& root, std::vector<NoteSummary>& out);
bool parse_hits(const json_lite::Value& root, std::vector<NoteHit>& out);
bool parse_layout_reply(const json_lite::Value& root, Snapshot& out, bool* missing);
bool parse_anchors_reply(const json_lite::Value& root,
                         std::vector<std::pair<std::string, std::string>>& out);

// Drop onto a board: Cross picks one slug or none. Empty chosen means none.
// Never returns the first anchor unless that slug was chosen.
bool drop_needs_anchor_pick(const std::vector<std::pair<std::string, std::string>>& anchors);
std::string resolve_drop_anchor(const std::vector<std::pair<std::string, std::string>>& anchors,
                                const std::string& chosen);
std::string excerpt_for_anchor(const std::vector<std::pair<std::string, std::string>>& anchors,
                               const std::string& slug);

// Screen navigation from a card click: editor for notes, library for papers
// (the knowledge-editor / PDF-reader lanes own those screens).
std::string navigation_screen(const CardOpenTarget& target);

}  // namespace rp::dashboard::whiteboard
