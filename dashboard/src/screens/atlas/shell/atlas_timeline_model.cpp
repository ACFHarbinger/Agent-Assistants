#include "screens/atlas/shell/atlas_timeline_model.hpp"

#include <algorithm>
#include <cctype>
#include <map>

#include "screens/atlas/common/atlas_json.hpp"

namespace rp::dashboard::atlas_shell {

namespace {

using rp::dashboard::atlas_json::JsonParser;
using rp::dashboard::atlas_json::JsonValue;

std::string lower(std::string_view text) {
  std::string out(text);
  std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return std::tolower(c); });
  return out;
}

// Drops emphasis marks and keeps the label of [label](target).
std::string plain(std::string_view markdown) {
  std::string out;
  for (std::size_t i = 0; i < markdown.size(); ++i) {
    const char c = markdown[i];
    if (c == '*' || c == '`' || c == '[') continue;
    if (c == ']' && i + 1 < markdown.size() && markdown[i + 1] == '(') {
      const auto close = markdown.find(')', i + 1);
      if (close != std::string_view::npos) {
        i = close;
        continue;
      }
    }
    out += c;
  }
  return out;
}

bool read_group(const JsonValue& root, const char* key, TimelineGroup group, LoreTimeline& out, std::string* error) {
  const JsonValue* rows = root.get(key);
  if (!rows || !rows->is_array()) {
    if (error) *error = std::string("timeline reply has no \"") + key + "\" list";
    return false;
  }
  int number = 0;
  for (const JsonValue& row : *rows->as_array()) {
    TimelineEvent event;
    event.id = row.str_or("id");
    event.group = group;
    if (group == TimelineGroup::kSpine) event.number = ++number;
    event.text = plain(row.str_or("text"));
    if (event.id.empty() || event.text.empty()) {
      if (error) *error = std::string("timeline event in \"") + key + "\" lacks an id or text";
      return false;
    }
    if (const JsonValue* source = row.get("source")) {
      event.file = source->str_or("file");
      event.anchor = source->str_or("anchor");
      event.line = source->int_or("line");
    }
    if (const JsonValue* ids = row.get("entity_ids"); ids && ids->is_array()) {
      for (const JsonValue& id : *ids->as_array()) event.entity_ids.push_back(id.as_string());
    }
    out.events.push_back(std::move(event));
  }
  return true;
}

}  // namespace

std::string timeline_title(std::string_view text) {
  const auto stop = text.find('.');
  std::string_view head = text.substr(0, stop);
  if (head.size() <= 60) return std::string(head);
  const auto space = head.rfind(' ', 60);
  return std::string(head.substr(0, space == std::string_view::npos ? 60 : space)) + "…";
}

bool parse_lore_timeline_json(std::string_view json_text, LoreTimeline& out, std::string* error_out) {
  JsonValue root;
  std::string parse_error;
  if (!JsonParser(json_text).parse(root, &parse_error) || !root.is_object()) {
    if (error_out) *error_out = parse_error.empty() ? "timeline reply is not an object" : parse_error;
    return false;
  }
  LoreTimeline timeline;
  if (!read_group(root, "spine", TimelineGroup::kSpine, timeline, error_out) ||
      !read_group(root, "constrained", TimelineGroup::kRelative, timeline, error_out) ||
      !read_group(root, "unplaced", TimelineGroup::kUnplaced, timeline, error_out)) {
    return false;
  }
  std::map<std::string, std::string> titles;
  for (const auto& event : timeline.events) titles[event.id] = timeline_title(event.text);
  if (const JsonValue* rows = root.get("constraints"); rows && rows->is_array()) {
    for (const JsonValue& row : *rows->as_array()) {
      const std::string before = row.str_or("before");
      const std::string after = row.str_or("after");
      for (auto& event : timeline.events) {
        if (event.group != TimelineGroup::kRelative) continue;
        if (event.id == before && titles.count(after)) event.placements.push_back("before " + titles[after]);
        if (event.id == after && titles.count(before)) event.placements.push_back("after " + titles[before]);
      }
    }
  }
  out = std::move(timeline);
  return true;
}

std::vector<TimelineEvent> filter_timeline(const LoreTimeline& timeline, std::string_view query) {
  const std::string needle = lower(query);
  std::vector<TimelineEvent> shown;
  for (const auto& event : timeline.events) {
    bool match = needle.empty() || lower(event.text).find(needle) != std::string::npos ||
                 lower(event.id).find(needle) != std::string::npos;
    for (const auto& id : event.entity_ids) match = match || lower(id).find(needle) != std::string::npos;
    if (match) shown.push_back(event);
  }
  return shown;
}

std::string format_timeline_fetch_error(int http_status, std::string_view transport_error,
                                        std::string_view response_body) {
  if (http_status == 0) {
    std::string message = "Control server unreachable while fetching /lore/timeline";
    if (!transport_error.empty()) message += " (" + std::string(transport_error) + ")";
    return message + ".";
  }
  std::string message = "/lore/timeline answered HTTP " + std::to_string(http_status);
  JsonValue body;
  std::string ignored;
  if (JsonParser(response_body).parse(body, &ignored) && body.is_object() && !body.str_or("error").empty()) {
    message += ": " + body.str_or("error");
  }
  return message;
}

}  // namespace rp::dashboard::atlas_shell
