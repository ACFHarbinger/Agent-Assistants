// Helpers shared by the ca_settings_core*.cpp files.
#pragma once

#include "ca_settings_core.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <ctime>

namespace rp::dashboard::ca_settings {

namespace detail_ca_settings_core {

using ca_overview_ops::array_at;
using ca_overview_ops::bool_at;
using ca_overview_ops::error_text;
using ca_overview_ops::format_number;
using ca_overview_ops::int_at;
using ca_overview_ops::num_at;
using ca_overview_ops::opt_bool_at;
using ca_overview_ops::opt_num_at;
using ca_overview_ops::opt_str_at;
using ca_overview_ops::parse_json;
using ca_overview_ops::query_value;
using ca_overview_ops::str_at;
using ca_overview_ops::strings_at;
using json_util::JsonArray;
using json_util::JsonObject;
using json_util::JsonValue;

inline std::string trim(const std::string& text) {
  const auto first = text.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) return {};
  const auto last = text.find_last_not_of(" \t\r\n");
  return text.substr(first, last - first + 1);
}

inline std::string dump(const JsonObject& object) { return json_util::json_stringify(JsonValue(object)); }

// null for "", else the text.
inline JsonValue text_or_null(const std::string& text) {
  return text.empty() ? JsonValue(nullptr) : JsonValue(text);
}

inline std::optional<int64_t> opt_int_at(const JsonValue& obj, const std::string& key) {
  const auto value = opt_num_at(obj, key);
  if (!value) return std::nullopt;
  return static_cast<int64_t>(std::llround(*value));
}

inline const JsonArray* root_array(const std::string& body, JsonValue& root) {
  if (!parse_json(body, root)) return nullptr;
  return root.as_array();
}

}  // namespace detail_ca_settings_core

}  // namespace rp::dashboard::ca_settings
