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

std::vector<std::string> strings_of(const json_lite::Value* v) {
  std::vector<std::string> out;
  if (!v || !v->is_array()) return out;
  for (const auto& item : v->arr_val) {
    if (item.is_string()) out.push_back(item.str_val);
  }
  return out;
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

json_lite::Value snapshot_to_json(const Snapshot& snap) {
  json_lite::Value cards = json_lite::Value::array();
  for (const auto& card : snap.cards) {
    json_lite::Value obj = json_lite::Value::object({
        {"id", json_lite::Value::string(card.id)},
        {"noteId", json_lite::Value::string(card.note_id)},
        {"title", json_lite::Value::string(card.title)},
        {"supertag", json_lite::Value::string(card.supertag)},
        {"preview", json_lite::Value::string(card.preview)},
        {"anchor", json_lite::Value::string(card.anchor)},
        {"x", json_lite::Value::number(card.x)},
        {"y", json_lite::Value::number(card.y)},
        {"w", json_lite::Value::number(card.w)},
        {"h", json_lite::Value::number(card.h)},
    });
    cards.arr_val.push_back(std::move(obj));
  }
  json_lite::Value arrows = json_lite::Value::array();
  for (const auto& arrow : snap.arrows) {
    json_lite::Value obj = json_lite::Value::object({
        {"id", json_lite::Value::string(arrow.id)},
        {"from", json_lite::Value::string(arrow.from_note)},
        {"to", json_lite::Value::string(arrow.to_note)},
        {"kind", json_lite::Value::string(relation_kind_to_string(arrow.kind))},
        {"fromShape", json_lite::Value::string(arrow.from_shape)},
        {"toShape", json_lite::Value::string(arrow.to_shape)},
    });
    arrows.arr_val.push_back(std::move(obj));
  }
  return json_lite::Value::object({
      {"version", json_lite::Value::integer(snap.version)},
      {"cards", std::move(cards)},
      {"arrows", std::move(arrows)},
  });
}

bool parse_snapshot(const json_lite::Value& root, Snapshot* out, std::string* error) {
  if (!out) return false;
  if (!root.is_object()) {
    if (error) *error = "whiteboard layout is not JSON";
    return false;
  }
  Snapshot snap;
  snap.version = static_cast<int>(root.int_or("version", kLayoutVersion));
  const auto* cards = root.find("cards");
  if (cards && cards->is_array()) {
    for (const auto& item : cards->arr_val) {
      if (!item.is_object()) continue;
      NoteCard card;
      card.id = item.string_or("id");
      card.note_id = item.string_or("noteId");
      card.title = item.string_or("title");
      card.supertag = item.string_or("supertag");
      card.preview = item.string_or("preview");
      card.anchor = item.string_or("anchor");
      card.x = item.find("x") && item.find("x")->is_number()
                   ? (item.find("x")->type == json_lite::Value::Type::Int
                          ? static_cast<double>(item.find("x")->int_val)
                          : item.find("x")->double_val)
                   : 0;
      card.y = item.find("y") && item.find("y")->is_number()
                   ? (item.find("y")->type == json_lite::Value::Type::Int
                          ? static_cast<double>(item.find("y")->int_val)
                          : item.find("y")->double_val)
                   : 0;
      card.w = item.find("w") && item.find("w")->is_number()
                   ? (item.find("w")->type == json_lite::Value::Type::Int
                          ? static_cast<double>(item.find("w")->int_val)
                          : item.find("w")->double_val)
                   : kNoteCardWidth;
      card.h = item.find("h") && item.find("h")->is_number()
                   ? (item.find("h")->type == json_lite::Value::Type::Int
                          ? static_cast<double>(item.find("h")->int_val)
                          : item.find("h")->double_val)
                   : kNoteCardHeight;
      snap.cards.push_back(std::move(card));
    }
  }
  const auto* arrows = root.find("arrows");
  if (arrows && arrows->is_array()) {
    for (const auto& item : arrows->arr_val) {
      if (!item.is_object()) continue;
      Arrow arrow;
      arrow.id = item.string_or("id");
      arrow.from_note = item.string_or("from");
      arrow.to_note = item.string_or("to");
      arrow.from_shape = item.string_or("fromShape");
      arrow.to_shape = item.string_or("toShape");
      arrow.kind = relation_kind_from_string(item.string_or("kind", kDefaultRelation));
      snap.arrows.push_back(std::move(arrow));
    }
  }
  *out = std::move(snap);
  return true;
}

bool parse_snapshot_text(const std::string& text, Snapshot* out, std::string* error) {
  json_lite::Value root;
  if (!json_lite::parse(text, root)) {
    if (error) *error = "whiteboard layout is not JSON";
    return false;
  }
  return parse_snapshot(root, out, error);
}

std::string dump_snapshot(const Snapshot& snap) { return json_lite::dump(snapshot_to_json(snap)); }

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

std::string boards_path() { return "/ca/whiteboard"; }
std::string board_path(const std::string& board_id) { return "/ca/whiteboard/" + board_id; }
std::string layout_path(const std::string& board_id) {
  return "/ca/whiteboard/" + board_id + "/layout";
}
std::string export_path(const std::string& board_id) {
  return "/ca/whiteboard/" + board_id + "/export";
}
std::string search_path(const std::string& query) {
  std::string out = "/ca/whiteboard/search?query=";
  for (unsigned char c : query) {
    if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      out.push_back(static_cast<char>(c));
    } else if (c == ' ') {
      out.push_back('+');
    } else {
      char buf[8];
      std::snprintf(buf, sizeof(buf), "%%%02X", c);
      out += buf;
    }
  }
  return out;
}
std::string note_path(const std::string& note_id) { return "/ca/whiteboard/notes/" + note_id; }
std::string note_anchors_path(const std::string& note_id) {
  return "/ca/whiteboard/notes/" + note_id + "/anchors";
}
std::string paper_path_route(const std::string& paper_id) {
  return "/ca/whiteboard/papers/" + paper_id;
}

std::string create_board_body(const std::string& title) {
  return json_lite::dump(json_lite::Value::object({{"title", json_lite::Value::string(title)}}));
}

std::string layout_body(const Snapshot& snap) {
  return json_lite::dump(json_lite::Value::object({{"layout", snapshot_to_json(snap)}}));
}

std::string patch_relations_body(const std::string& field, const std::vector<std::string>& ids) {
  json_lite::Value arr = json_lite::Value::array();
  for (const auto& id : ids) arr.arr_val.push_back(json_lite::Value::string(id));
  return json_lite::dump(json_lite::Value::object({{field, std::move(arr)}}));
}

bool parse_note(const json_lite::Value& root, NoteRecord& out) {
  if (!root.is_object()) return false;
  out.id = root.string_or("id");
  out.title = root.string_or("title");
  out.path = root.string_or("path");
  out.body = root.string_or("body");
  out.node_type = root.string_or("node_type", "note");
  out.supertags = strings_of(root.find("supertags"));
  out.links = strings_of(root.find("links"));
  out.related = strings_of(root.find("related"));
  out.concerns = strings_of(root.find("concerns"));
  out.might_unblock = strings_of(root.find("might_unblock"));
  out.paper_path = root.string_or("paper_path");
  out.anchors.clear();
  const auto* anchors = root.find("anchors");
  if (anchors && anchors->is_array()) {
    for (const auto& item : anchors->arr_val) {
      if (!item.is_object()) continue;
      out.anchors.emplace_back(item.string_or("slug"), item.string_or("excerpt"));
    }
  }
  return !out.id.empty();
}

bool parse_notes_list(const json_lite::Value& root, std::vector<NoteSummary>& out) {
  if (!root.is_array()) return false;
  out.clear();
  for (const auto& item : root.arr_val) {
    if (!item.is_object()) continue;
    NoteSummary summary;
    summary.id = item.string_or("id");
    summary.title = item.string_or("title");
    summary.path = item.string_or("path");
    summary.supertags = strings_of(item.find("supertags"));
    if (!summary.id.empty()) out.push_back(std::move(summary));
  }
  return true;
}

bool parse_hits(const json_lite::Value& root, std::vector<NoteHit>& out) {
  if (!root.is_array()) return false;
  out.clear();
  for (const auto& item : root.arr_val) {
    if (!item.is_object()) continue;
    NoteHit hit;
    hit.id = item.string_or("id");
    hit.title = item.string_or("title");
    hit.path = item.string_or("path");
    if (const auto* score = item.find("score"); score && score->is_number()) {
      hit.score = score->type == json_lite::Value::Type::Int ? static_cast<double>(score->int_val)
                                                            : score->double_val;
    }
    if (!hit.id.empty()) out.push_back(std::move(hit));
  }
  return true;
}

bool parse_layout_reply(const json_lite::Value& root, Snapshot& out, bool* missing) {
  if (!root.is_object()) return false;
  const auto* layout = root.find("layout");
  if (!layout || layout->is_null()) {
    if (missing) *missing = true;
    out = Snapshot{};
    return true;
  }
  if (missing) *missing = false;
  return parse_snapshot(*layout, &out, nullptr);
}

std::string navigation_screen(const CardOpenTarget& target) {
  return target.reader ? "library" : "editor";
}

}  // namespace rp::dashboard::whiteboard
