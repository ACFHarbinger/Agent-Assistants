#include "screens/whiteboard/whiteboard_core.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <regex>
#include <sstream>

namespace rp::dashboard::whiteboard {

namespace {

std::vector<std::string> strings_of(const json_lite::Value* v) {
  std::vector<std::string> out;
  if (!v || !v->is_array()) return out;
  for (const auto& item : v->arr_val) {
    if (item.is_string()) out.push_back(item.str_val);
  }
  return out;
}
}  // namespace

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

bool parse_anchors_reply(const json_lite::Value& root,
                         std::vector<std::pair<std::string, std::string>>& out) {
  out.clear();
  const json_lite::Value* list = nullptr;
  if (root.is_array()) {
    list = &root;
  } else if (root.is_object()) {
    list = root.find("anchors");
  } else {
    return false;
  }
  if (!list) return true;
  if (!list->is_array()) return false;
  for (const auto& item : list->arr_val) {
    if (!item.is_object()) continue;
    const std::string slug = item.string_or("slug");
    if (slug.empty()) continue;
    out.emplace_back(slug, item.string_or("excerpt"));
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
