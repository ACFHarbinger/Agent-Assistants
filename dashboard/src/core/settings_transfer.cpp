#include "core/settings_transfer.hpp"

#include <charconv>

#include "core/json/json_util.hpp"

namespace rp::dashboard {

namespace {

bool starts_with(std::string_view text, std::string_view prefix) {
  return text.substr(0, prefix.size()) == prefix;
}

const PreferenceDefinition* find_row(const std::vector<PreferenceDefinition>& catalog,
                                     const std::string& key) {
  for (const auto& row : catalog) {
    if (row.key == key) return &row;
  }
  return nullptr;
}

// A JSON scalar as the text coerce_preference expects; false for arrays, objects and null.
bool scalar_text(const json_util::JsonValue& value, std::string& out) {
  if (value.is_string()) {
    out = value.as_string();
    return true;
  }
  if (value.is_bool()) {
    out = value.as_bool() ? "true" : "false";
    return true;
  }
  if (value.is_int()) {
    out = std::to_string(value.as_int());
    return true;
  }
  if (value.is_number()) {
    char buf[32];
    const auto written = std::to_chars(buf, buf + sizeof(buf), value.as_double());
    out.assign(buf, written.ptr);
    return true;
  }
  return false;
}

}  // namespace

bool transferable_key(std::string_view key) {
  if (key == "ui.last_screen") return false;
  return starts_with(key, "ui.") || starts_with(key, "screen_defaults.");
}

std::string settings_file_json(const std::map<std::string, std::string>& values,
                               const std::string& exported_at) {
  json_util::JsonObject kept;
  for (const auto& [key, value] : values) {
    if (transferable_key(key)) kept[key] = value;
  }
  json_util::JsonObject root;
  root["schema"] = kSettingsFileSchema;
  root["kind"] = kSettingsFileKind;
  root["exported_at"] = exported_at;
  root["values"] = std::move(kept);
  return json_util::json_stringify(root, true) + "\n";
}

SettingsFileRead read_settings_file(std::string_view text,
                                    const std::vector<PreferenceDefinition>& catalog) {
  SettingsFileRead out;
  if (text.size() > kSettingsFileMaxBytes) {
    out.error = "The file is larger than 1 MB.";
    return out;
  }
  json_util::JsonValue root;
  if (!json_util::json_parse(std::string(text), root) || !root.is_object()) {
    out.error = "The file is not a settings file (not a JSON object).";
    return out;
  }
  const auto* kind = root.find("kind");
  const auto* schema = root.find("schema");
  if (!kind || kind->as_string() != kSettingsFileKind) {
    out.error = "The file is not a dashboard settings file.";
    return out;
  }
  if (!schema || !schema->is_int() || schema->as_int() != kSettingsFileSchema) {
    out.error = "The settings file uses an unknown schema.";
    return out;
  }
  const auto* values = root.find("values");
  const auto* object = values ? values->as_object() : nullptr;
  if (!object) {
    out.error = "The settings file has no values.";
    return out;
  }
  std::map<std::string, std::string> accepted;
  for (const auto& [key, value] : *object) {
    const PreferenceDefinition* row = find_row(catalog, key);
    if (!transferable_key(key) || !row || row->scope == PreferenceScope::kSession) {
      ++out.ignored;
      continue;
    }
    std::string raw;
    const auto canonical = scalar_text(value, raw) ? accept_preference(*row, raw) : std::nullopt;
    if (!canonical) {
      out.rejected.push_back(key);
      continue;
    }
    accepted[key] = *canonical;
  }
  if (!out.rejected.empty()) {
    out.error = "Some values were rejected, so nothing was imported.";
    return out;
  }
  out.values = std::move(accepted);
  out.ok = true;
  return out;
}

}  // namespace rp::dashboard
