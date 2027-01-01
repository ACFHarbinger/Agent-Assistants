#include "screens/whiteboard/whiteboard_core.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <regex>
#include <sstream>

namespace rp::dashboard::whiteboard {

namespace {

std::string trim_copy(std::string s) {
  auto not_space = [](unsigned char c) { return !std::isspace(c); };
  s.erase(s.begin(), std::find_if(s.begin(), s.end(), not_space));
  s.erase(std::find_if(s.rbegin(), s.rend(), not_space).base(), s.end());
  return s;
}

std::string collapse_ws(const std::string& body) {
  std::string out;
  out.reserve(body.size());
  bool space = false;
  for (unsigned char c : body) {
    if (std::isspace(c)) {
      space = true;
      continue;
    }
    if (space && !out.empty()) out.push_back(' ');
    space = false;
    out.push_back(static_cast<char>(c));
  }
  return out;
}

std::string next_shape_id() {
  static int n = 0;
  return "shape:" + std::to_string(++n);
}

const std::vector<std::string>* field_of(const NoteRecord& note, RelationKind kind) {
  switch (kind) {
    case RelationKind::Related:
      return &note.related;
    case RelationKind::Concerns:
      return &note.concerns;
    case RelationKind::MightUnblock:
      return &note.might_unblock;
  }
  return &note.related;
}


}  // namespace

std::string card_preview(const std::string& body, int max_chars) {
  std::string text = collapse_ws(body);
  if (text.empty()) return "";
  std::vector<std::string> lines;
  std::string rest = text;
  while (lines.size() < 2 && !rest.empty()) {
    const std::string slice = rest.substr(0, static_cast<std::size_t>(max_chars));
    const auto cut = (slice.size() < rest.size()) ? slice.find_last_of(' ') : std::string::npos;
    const std::string line = (cut != std::string::npos && cut > 0) ? slice.substr(0, cut) : slice;
    lines.push_back(line);
    rest = trim_copy(rest.substr(line.size()));
  }
  std::string out = lines[0];
  if (lines.size() > 1) out += "\n" + lines[1];
  return out;
}

std::string board_window_name(const std::string& board_id) {
  std::string name = "whiteboard-" + board_id;
  if (name.size() > 48) name.resize(48);
  return name;
}

std::optional<std::string> board_id_from_label(const std::string& label) {
  static const std::string prefix = "detached-whiteboard-";
  if (label.size() <= prefix.size() || label.compare(0, prefix.size(), prefix) != 0) {
    return std::nullopt;
  }
  std::string id = label.substr(prefix.size());
  if (id.empty()) return std::nullopt;
  return id;
}

bool is_relation_kind(const std::string& value) {
  return value == "related" || value == "concerns" || value == "might_unblock";
}

RelationKind relation_kind_from_string(const std::string& value) {
  if (value == "concerns") return RelationKind::Concerns;
  if (value == "might_unblock") return RelationKind::MightUnblock;
  return RelationKind::Related;
}

std::string relation_kind_to_string(RelationKind kind) {
  switch (kind) {
    case RelationKind::Concerns:
      return "concerns";
    case RelationKind::MightUnblock:
      return "might_unblock";
    case RelationKind::Related:
      return "related";
  }
  return "related";
}

std::string relation_label(RelationKind kind) {
  switch (kind) {
    case RelationKind::Related:
      return "Related";
    case RelationKind::Concerns:
      return "Concerns";
    case RelationKind::MightUnblock:
      return "Might unblock";
  }
  return "Related";
}

std::string relation_field(RelationKind kind) { return relation_kind_to_string(kind); }

ArrowStyle arrow_style_for(RelationKind kind) {
  if (kind == RelationKind::Related) return {"grey", "s", "dotted"};
  if (kind == RelationKind::Concerns) return {"black", "m", "solid"};
  return {"blue", "m", "solid"};
}

std::vector<std::string> add_relation(const std::vector<std::string>& list,
                                      const std::string& target) {
  if (std::find(list.begin(), list.end(), target) != list.end()) return list;
  auto next = list;
  next.push_back(target);
  return next;
}

std::vector<std::string> remove_relation(const std::vector<std::string>& list,
                                         const std::string& target) {
  std::vector<std::string> next;
  next.reserve(list.size());
  for (const auto& item : list) {
    if (item != target) next.push_back(item);
  }
  return next;
}

ArrowDiff relation_diff(const std::map<std::string, ArrowRecord>& previous,
                        const std::map<std::string, ArrowRecord>& current) {
  ArrowDiff diff;
  for (const auto& [id, record] : current) {
    if (previous.find(id) == previous.end()) diff.added.push_back(record);
  }
  for (const auto& [id, record] : previous) {
    if (current.find(id) == current.end()) diff.removed.push_back(record);
  }
  return diff;
}

std::vector<std::string> notes_on_board(const std::vector<NoteCardData>& cards) {
  std::vector<std::string> ids;
  for (const auto& card : cards) {
    if (std::find(ids.begin(), ids.end(), card.note_id) == ids.end()) ids.push_back(card.note_id);
  }
  return ids;
}

std::vector<ArrowRecord> board_relations(const std::vector<NoteCardData>& cards,
                                         const std::map<std::string, NoteRecord>& notes) {
  const auto on_board_list = notes_on_board(cards);
  std::vector<std::string> on_board = on_board_list;
  std::vector<ArrowRecord> records;
  std::vector<std::string> seen;
  for (const auto& card : cards) {
    auto it = notes.find(card.note_id);
    if (it == notes.end()) continue;
    const NoteRecord& note = it->second;
    const RelationKind kinds[3] = {RelationKind::Related, RelationKind::Concerns,
                                   RelationKind::MightUnblock};
    for (RelationKind kind : kinds) {
      for (const auto& target : *field_of(note, kind)) {
        if (std::find(on_board.begin(), on_board.end(), target) == on_board.end()) continue;
        const std::string key = card.note_id + "|" + target + "|" + relation_kind_to_string(kind);
        if (std::find(seen.begin(), seen.end(), key) != seen.end()) continue;
        seen.push_back(key);
        records.push_back({card.note_id, target, kind});
      }
    }
  }
  return records;
}

bool is_board_note(const NoteSummary& summary) {
  return std::find(summary.supertags.begin(), summary.supertags.end(), "Whiteboard") !=
         summary.supertags.end();
}

bool is_block_slug(const std::string& slug) {
  static const std::regex re("^[A-Za-z0-9][A-Za-z0-9-]*$");
  return std::regex_match(slug, re);
}

std::string card_supertag(const std::vector<std::string>& supertags) {
  if (std::find(supertags.begin(), supertags.end(), kPaperSupertag) != supertags.end()) {
    return kPaperSupertag;
  }
  return supertags.empty() ? std::string() : supertags.front();
}

CardOpenTarget card_open_target(const CardOpenSource& card) {
  CardOpenTarget target;
  target.title = card.title;
  if (!card.anchor.empty() && is_block_slug(card.anchor)) target.block = card.anchor;
  if (card.supertag == kPaperSupertag) {
    target.reader = true;
    target.id = card.note_id;
  } else {
    target.reader = false;
    target.id = card.note_id;
  }
  return target;
}

CardOpenTarget resolve_open_target(const CardOpenSource& card, bool has_stored_pdf) {
  CardOpenTarget target = card_open_target(card);
  if (target.reader && !has_stored_pdf) target.reader = false;
  return target;
}

std::string open_title(const std::string& supertag) {
  return supertag == kPaperSupertag ? "Open PDF" : "Open note";
}

NoteCard make_note_card(const std::string& note_id, const std::string& title,
                        const std::string& supertag, const std::string& preview,
                        const std::string& anchor, double x, double y,
                        const std::string& shape_id) {
  NoteCard card;
  card.id = shape_id.empty() ? next_shape_id() : shape_id;
  card.note_id = note_id;
  card.title = title.empty() ? "Untitled" : title;
  card.supertag = supertag;
  card.preview = preview;
  card.anchor = anchor;
  card.x = x;
  card.y = y;
  card.w = kNoteCardWidth;
  card.h = kNoteCardHeight;
  return card;
}

std::pair<int, int> resize_note_card(double width, double height, double scale_x, double scale_y) {
  const int w = static_cast<int>(std::llround(width * scale_x));
  const int h = static_cast<int>(std::llround(height * scale_y));
  return {std::max(kNoteCardMinWidth, w), std::max(kNoteCardMinHeight, h)};
}

LayoutSaver::LayoutSaver(std::function<void(const std::string&)> save, int delay_ms)
    : save_(std::move(save)), delay_ms_(delay_ms) {}

void LayoutSaver::schedule(std::string snapshot) {
  pending_ = std::move(snapshot);
  if (!armed_) {
    armed_ = true;
    elapsed_ms_ = 0;
  }
}

void LayoutSaver::flush() {
  if (armed_) fire();
}

void LayoutSaver::dispose() {
  armed_ = false;
  pending_.reset();
  elapsed_ms_ = 0;
}

void LayoutSaver::advance(int elapsed_ms) {
  if (!armed_) return;
  elapsed_ms_ += elapsed_ms;
  if (elapsed_ms_ >= delay_ms_) fire();
}

void LayoutSaver::fire() {
  armed_ = false;
  elapsed_ms_ = 0;
  if (!pending_) return;
  std::string snapshot = *pending_;
  pending_.reset();
  if (save_) save_(snapshot);
}

Snapshot BoardCanvas::snapshot() const {
  Snapshot snap;
  snap.version = kLayoutVersion;
  snap.cards = cards_;
  snap.arrows = arrows_;
  return snap;
}

bool BoardCanvas::load_snapshot(const Snapshot& snap) {
  cards_ = snap.cards;
  arrows_ = snap.arrows;
  return true;
}

NoteCard BoardCanvas::add_card(const NoteRecord& note, double x, double y, const std::string& anchor,
                               const std::string& excerpt, const std::string& shape_id) {
  const std::string preview = anchor.empty() ? card_preview(note.body) : excerpt;
  NoteCard card = make_note_card(note.id, note.title, card_supertag(note.supertags), preview, anchor,
                                 x, y, shape_id);
  cards_.push_back(card);
  return card;
}

Arrow BoardCanvas::draw_arrow(const std::string& arrow_id, const std::string& from_shape,
                              const std::string& to_shape, RelationKind drawn_kind) {
  Arrow arrow;
  arrow.id = arrow_id.empty() ? next_shape_id() : arrow_id;
  arrow.from_shape = from_shape;
  arrow.to_shape = to_shape;
  arrow.kind = drawn_kind;
  for (const auto& card : cards_) {
    if (card.id == from_shape) arrow.from_note = card.note_id;
    if (card.id == to_shape) arrow.to_note = card.note_id;
  }
  if (!arrow.from_note.empty() && arrow.from_note != arrow.to_note) arrows_.push_back(arrow);
  return arrow;
}

void BoardCanvas::delete_shapes(const std::vector<std::string>& ids) {
  cards_.erase(std::remove_if(cards_.begin(), cards_.end(),
                              [&](const NoteCard& card) {
                                return std::find(ids.begin(), ids.end(), card.id) != ids.end();
                              }),
               cards_.end());
  arrows_.erase(std::remove_if(arrows_.begin(), arrows_.end(),
                               [&](const Arrow& arrow) {
                                 if (std::find(ids.begin(), ids.end(), arrow.id) != ids.end()) {
                                   return true;
                                 }
                                 return std::find(ids.begin(), ids.end(), arrow.from_shape) != ids.end() ||
                                        std::find(ids.begin(), ids.end(), arrow.to_shape) != ids.end();
                               }),
                arrows_.end());
}

void BoardCanvas::move_card(const std::string& shape_id, double x, double y) {
  for (auto& card : cards_) {
    if (card.id == shape_id) {
      card.x = x;
      card.y = y;
      return;
    }
  }
}

std::vector<NoteCardData> BoardCanvas::cards_on_canvas() const {
  std::vector<NoteCardData> cards;
  for (const auto& card : cards_) {
    if (card.note_id.empty()) continue;
    cards.push_back({card.note_id, card.anchor, card.id});
  }
  return cards;
}

std::map<std::string, ArrowRecord> BoardCanvas::arrows_on_canvas() const {
  std::map<std::string, ArrowRecord> records;
  for (const auto& arrow : arrows_) {
    if (arrow.from_note.empty() || arrow.to_note.empty() || arrow.from_note == arrow.to_note) {
      continue;
    }
    records[arrow.id] = {arrow.from_note, arrow.to_note, arrow.kind};
  }
  return records;
}

std::vector<RelationWrite> BoardCanvas::apply_user_change(
    const std::map<std::string, ArrowRecord>& previous) {
  std::vector<RelationWrite> writes;
  if (applying) return writes;
  const auto current = arrows_on_canvas();
  const ArrowDiff diff = relation_diff(previous, current);
  const auto cards = cards_on_canvas();
  auto on_board = [&](const std::string& note_id) {
    return std::any_of(cards.begin(), cards.end(),
                       [&](const NoteCardData& card) { return card.note_id == note_id; });
  };
  for (const auto& record : diff.added) {
    writes.push_back({record.from, record.kind, record.to, true});
  }
  for (const auto& record : diff.removed) {
    if (on_board(record.from) && on_board(record.to)) {
      writes.push_back({record.from, record.kind, record.to, false});
    }
  }
  return writes;
}

std::vector<ArrowRecord> BoardCanvas::render_graph_arrows(
    const std::map<std::string, NoteRecord>& notes) {
  const auto existing = arrows_on_canvas();
  auto has_pair = [&](const ArrowRecord& record) {
    for (const auto& [id, candidate] : existing) {
      (void)id;
      if (candidate.from == record.from && candidate.to == record.to &&
          candidate.kind == record.kind) {
        return true;
      }
    }
    return false;
  };
  const auto cards = cards_on_canvas();
  std::vector<ArrowRecord> created;
  applying = true;
  for (const auto& record : board_relations(cards, notes)) {
    if (has_pair(record)) continue;
    std::string from_shape;
    std::string to_shape;
    for (const auto& card : cards) {
      if (from_shape.empty() && card.note_id == record.from) from_shape = card.shape_id;
      if (to_shape.empty() && card.note_id == record.to) to_shape = card.shape_id;
    }
    if (from_shape.empty() || to_shape.empty()) continue;
    draw_arrow(next_shape_id(), from_shape, to_shape, record.kind);
    created.push_back(record);
  }
  applying = false;
  return created;
}

const NoteCard* BoardCanvas::find_card(const std::string& shape_id) const {
  for (const auto& card : cards_) {
    if (card.id == shape_id) return &card;
  }
  return nullptr;
}

bool drop_needs_anchor_pick(const std::vector<std::pair<std::string, std::string>>& anchors) {
  return !anchors.empty();
}

std::string resolve_drop_anchor(const std::vector<std::pair<std::string, std::string>>& anchors,
                                const std::string& chosen) {
  if (chosen.empty()) return "";
  for (const auto& anchor : anchors) {
    if (anchor.first == chosen) return chosen;
  }
  return "";
}

std::string excerpt_for_anchor(const std::vector<std::pair<std::string, std::string>>& anchors,
                               const std::string& slug) {
  if (slug.empty()) return "";
  for (const auto& anchor : anchors) {
    if (anchor.first == slug) return anchor.second;
  }
  return "";
}

}  // namespace rp::dashboard::whiteboard
