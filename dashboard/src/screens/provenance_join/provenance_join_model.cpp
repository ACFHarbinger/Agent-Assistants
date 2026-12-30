#include "provenance_join_model.hpp"

#include "core/json/json_util.hpp"

namespace rp::dashboard::provenance_join {
namespace {

using rp::dashboard::json_util::JsonValue;

std::string value_text(const JsonValue& value) {
  if (value.is_null()) return "unknown";
  if (value.is_string()) return value.as_string();
  if (value.is_int()) return std::to_string(value.as_int());
  if (value.is_number()) {
    const double number = value.as_double();
    if (number == static_cast<double>(value.as_int())) return std::to_string(value.as_int());
    return std::to_string(number);
  }
  if (value.is_bool()) return value.as_bool() ? "true" : "false";
  if (value.is_object()) {
    if (const JsonValue* unknown = value.find("unknown"); unknown && unknown->as_bool())
      return "unknown";
    if (const JsonValue* inner = value.find("value")) return value_text(*inner);
  }
  return rp::dashboard::json_util::json_stringify(value);
}

}  // namespace

bool parse_join_json(const std::string& body, JoinView& out) {
  JsonValue root;
  if (!rp::dashboard::json_util::json_parse(body, root) || !root.is_object()) return false;
  JoinView parsed;
  if (const JsonValue* image = root.find("image")) parsed.image = image->as_string();
  if (const JsonValue* sha = root.find("sha256")) parsed.sha256 = sha->as_string();
  if (const JsonValue* queued = root.find("queued")) parsed.queued = queued->as_bool();
  if (const JsonValue* links = root.find("links"); links && links->is_array()) {
    for (const JsonValue& row : *links->as_array()) {
      if (!row.is_object()) continue;
      JoinLink link;
      if (const JsonValue* field = row.find("field")) link.field = field->as_string();
      if (const JsonValue* value = row.find("value")) link.value = value_text(*value);
      if (const JsonValue* strength = row.find("strength")) link.strength = strength->as_string();
      if (const JsonValue* source = row.find("source")) link.source = source->as_string();
      if (const JsonValue* fact = row.find("as_fact")) link.as_fact = fact->as_bool();
      if (link.strength == "guessed") link.as_fact = false;
      parsed.links.push_back(std::move(link));
    }
  }
  if (const JsonValue* facts = root.find("facts"); facts && facts->is_object()) {
    std::string text;
    for (const auto& [name, entry] : *facts->as_object()) {
      if (!text.empty()) text += "\n";
      std::string strength = "unknown";
      if (entry.is_object()) {
        if (const JsonValue* s = entry.find("strength")) strength = s->as_string();
        if (const JsonValue* unknown = entry.find("unknown"); unknown && unknown->as_bool())
          strength = "unknown";
      }
      if (strength == "guessed") strength = "unknown";
      text += name + ": " + value_text(entry) + " (" + strength + ")";
    }
    parsed.facts_text = text;
  }
  if (const JsonValue* guessed = root.find("guessed"); guessed && guessed->is_array()) {
    std::string text;
    for (const JsonValue& row : *guessed->as_array()) {
      if (!row.is_object()) continue;
      if (!text.empty()) text += "\n";
      const JsonValue* field = row.find("field");
      const JsonValue* value = row.find("value");
      text += std::string("guessed ") + (field ? field->as_string() : "") + "=" +
              (value ? value_text(*value) : "");
    }
    parsed.guessed_text = text;
  }
  out = std::move(parsed);
  return true;
}

bool parse_rerun_json(const std::string& body, RerunPreview& out) {
  JsonValue root;
  if (!rp::dashboard::json_util::json_parse(body, root) || !root.is_object()) return false;
  RerunPreview parsed;
  if (const JsonValue* queued = root.find("queued")) parsed.queued = queued->as_bool();
  parsed.queued = false;
  if (const JsonValue* complete = root.find("complete")) parsed.complete = complete->as_bool();
  if (const JsonValue* matches = root.find("matches_original"))
    parsed.matches_original = matches->as_bool();
  if (const JsonValue* submission = root.find("submission"))
    parsed.submission_text = rp::dashboard::json_util::json_stringify(*submission, true);
  out = std::move(parsed);
  return true;
}

std::string format_link_row(const JoinLink& link) {
  return link.field + " · " + link.value + " · " + link.strength + " · " + link.source;
}

bool guessed_shown_as_fact(const JoinView& view) {
  for (const JoinLink& link : view.links) {
    if (link.strength == "guessed" && link.as_fact) return true;
  }
  return view.facts_text.find("(guessed)") != std::string::npos;
}

}  // namespace rp::dashboard::provenance_join
