#include "spaced_review.hpp"

namespace rp::dashboard::review {

using json_util::JsonObject;
using json_util::JsonValue;

namespace {

bool parse_root(const std::string& body, JsonValue& out, std::string* error) {
  std::string why;
  if (!json_util::json_parse(body, out, &why)) {
    if (error) *error = "reply is not JSON: " + why;
    return false;
  }
  return true;
}

std::string str_field(const JsonValue& obj, const std::string& key,
                      const std::string& fallback = "") {
  const auto* value = obj.find(key);
  if (!value || !value->is_string()) return fallback;
  return value->as_string();
}

bool bool_field(const JsonValue& obj, const std::string& key, bool fallback = false) {
  const auto* value = obj.find(key);
  if (!value || !value->is_bool()) return fallback;
  return value->as_bool();
}

int int_field(const JsonValue& obj, const std::string& key, int fallback = 0) {
  const auto* value = obj.find(key);
  if (!value || !value->is_number()) return fallback;
  return static_cast<int>(value->as_int(fallback));
}

double num_field(const JsonValue& obj, const std::string& key, double fallback = 0) {
  const auto* value = obj.find(key);
  if (!value || !value->is_number()) return fallback;
  return value->as_double(fallback);
}

bool parse_item(const JsonValue& value, SpacedQueueItem& out) {
  if (!value.is_object()) return false;
  out = SpacedQueueItem{};
  out.lane = str_field(value, "lane");
  out.id = str_field(value, "id");
  if (out.id.empty()) return false;
  out.note_id = str_field(value, "note_id");
  out.title = str_field(value, "title");
  out.front = str_field(value, "front");
  out.back = str_field(value, "back");
  out.anchor_slug = str_field(value, "anchor_slug");
  out.due = num_field(value, "due");
  out.card_state = str_field(value, "card_state");
  out.leech = bool_field(value, "leech");
  out.target_id = str_field(value, "target_id");
  out.target_title = str_field(value, "target_title");
  out.reason = str_field(value, "reason");
  return true;
}

}  // namespace

bool parse_spaced_queue(const std::string& body, SpacedQueue& out, std::string* error) {
  JsonValue root;
  if (!parse_root(body, root, error)) return false;
  if (!root.is_object()) {
    if (error) *error = "reply is not a review queue";
    return false;
  }
  out = SpacedQueue{};
  if (const auto* items = root.find("items"); items && items->is_array()) {
    for (const auto& item : *items->as_array()) {
      SpacedQueueItem parsed;
      if (parse_item(item, parsed)) out.items.push_back(std::move(parsed));
    }
  }
  if (const auto* strict = root.find("strict"); strict && strict->is_object()) {
    SpacedStrict parsed;
    parsed.due_recall = int_field(*strict, "due_recall");
    parsed.due_resurface = int_field(*strict, "due_resurface");
    parsed.due_unblock = int_field(*strict, "due_unblock");
    parsed.overdue = int_field(*strict, "overdue");
    parsed.reviewed_today = int_field(*strict, "reviewed_today");
    parsed.daily_target = int_field(*strict, "daily_target");
    out.strict = parsed;
  }
  return true;
}

bool parse_spaced_card(const std::string& body, SpacedCard& out, std::string* error) {
  JsonValue root;
  if (!parse_root(body, root, error)) return false;
  const JsonValue* card = &root;
  if (root.is_object() && root.find("card") && root.find("card")->is_object()) {
    card = root.find("card");
  }
  if (!card->is_object()) {
    if (error) *error = "reply is not a review card";
    return false;
  }
  out = SpacedCard{};
  out.id = str_field(*card, "id");
  if (out.id.empty()) {
    if (error) *error = "reply is not a review card";
    return false;
  }
  out.note_id = str_field(*card, "note_id");
  out.front = str_field(*card, "front");
  out.back = str_field(*card, "back");
  out.state = str_field(*card, "state");
  out.due = num_field(*card, "due");
  out.reps = int_field(*card, "reps");
  out.lapses = int_field(*card, "lapses");
  out.suspended = bool_field(*card, "suspended");
  out.leech = bool_field(*card, "leech");
  return true;
}

bool parse_spaced_settings(const std::string& body, SpacedSettings& out, std::string* error) {
  JsonValue root;
  if (!parse_root(body, root, error)) return false;
  if (!root.is_object()) {
    if (error) *error = "reply is not review settings";
    return false;
  }
  out = SpacedSettings{};
  out.desired_retention = num_field(root, "desired_retention", 0.9);
  out.new_per_day = int_field(root, "new_per_day", 20);
  out.reviews_per_day = int_field(root, "reviews_per_day", 200);
  out.leech_lapses = int_field(root, "leech_lapses", 8);
  out.strict = bool_field(root, "strict");
  return true;
}

std::string spaced_queue_path(double now, const std::string& lanes, const std::string& order) {
  std::string path = "/ca/review/queue?now=" + json_util::json_stringify(JsonValue(now));
  if (!lanes.empty()) path += "&lanes=" + json_util::url_encode(lanes);
  if (!order.empty()) path += "&order=" + json_util::url_encode(order);
  return path;
}

std::string spaced_create_card_body(const std::string& note_id, double now) {
  return json_util::json_stringify(
      JsonValue(JsonObject{{"note_id", JsonValue(note_id)}, {"now", JsonValue(now)}}));
}

std::string spaced_grade_body(int rating, double now) {
  return json_util::json_stringify(
      JsonValue(JsonObject{{"rating", JsonValue(rating)}, {"now", JsonValue(now)}}));
}

std::string spaced_bury_body(const std::string& lane, const std::string& id, double now) {
  return json_util::json_stringify(JsonValue(JsonObject{
      {"lane", JsonValue(lane)}, {"id", JsonValue(id)}, {"now", JsonValue(now)}}));
}

std::string spaced_lane_label(const std::string& lane) {
  if (lane == "recall") return "Recall";
  if (lane == "resurface") return "Resurface";
  if (lane == "unblock") return "Unblock";
  return lane;
}

int count_lane(const SpacedQueue& queue, const std::string& lane) {
  int n = 0;
  for (const auto& item : queue.items) {
    if (item.lane == lane) ++n;
  }
  return n;
}

}  // namespace rp::dashboard::review
