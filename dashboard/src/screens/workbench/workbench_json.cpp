#include "screens/workbench/workbench_json.hpp"

#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <limits>
#include <sstream>

#include "workbench_json_detail.hpp"

namespace rp::dashboard::workbench {


JsonValue JsonValue::make_null() { return JsonValue{}; }

JsonValue JsonValue::make_bool(bool v) {
  JsonValue j;
  j.type = Type::Bool;
  j.bool_val = v;
  return j;
}

JsonValue JsonValue::make_int(std::int64_t v) {
  JsonValue j;
  j.type = Type::Int;
  j.int_val = v;
  j.double_val = static_cast<double>(v);
  return j;
}

JsonValue JsonValue::make_double(double v) {
  JsonValue j;
  j.type = Type::Double;
  j.double_val = v;
  return j;
}

JsonValue JsonValue::make_string(std::string v) {
  JsonValue j;
  j.type = Type::String;
  j.str_val = std::move(v);
  return j;
}

JsonValue JsonValue::make_array(std::vector<JsonValue> v) {
  JsonValue j;
  j.type = Type::Array;
  j.array_val = std::move(v);
  return j;
}

JsonValue JsonValue::make_object(std::vector<std::pair<std::string, JsonValue>> v) {
  JsonValue j;
  j.type = Type::Object;
  j.object_val = std::move(v);
  return j;
}

double JsonValue::as_number(double fallback) const {
  if (type == Type::Int) return static_cast<double>(int_val);
  if (type == Type::Double) return double_val;
  return fallback;
}

const JsonValue* JsonValue::find(const std::string& key) const {
  if (type != Type::Object) return nullptr;
  for (const auto& kv : object_val) {
    if (kv.first == key) return &kv.second;
  }
  return nullptr;
}

JsonValue* JsonValue::find_mut(const std::string& key) {
  if (type != Type::Object) return nullptr;
  for (auto& kv : object_val) {
    if (kv.first == key) return &kv.second;
  }
  return nullptr;
}

void JsonValue::set(std::string key, JsonValue val) {
  if (type != Type::Object) {
    type = Type::Object;
    object_val.clear();
  }
  for (auto& kv : object_val) {
    if (kv.first == key) {
      kv.second = std::move(val);
      return;
    }
  }
  object_val.emplace_back(std::move(key), std::move(val));
}

std::string format_int_c(std::int64_t v) {
  char buf[32];
  auto res = std::to_chars(buf, buf + sizeof(buf), v);
  if (res.ec == std::errc{}) return std::string(buf, res.ptr);
  return "0";
}

std::string format_double_c(double v) {
  if (!std::isfinite(v)) return "null";
  if (v == 0.0) return "0.0";
  char buf[64];
  auto res = std::to_chars(buf, buf + sizeof(buf), v);
  if (res.ec == std::errc{}) {
    std::string s(buf, res.ptr);
    if (s.find('.') == std::string::npos && s.find('e') == std::string::npos &&
        s.find('E') == std::string::npos) {
      s += ".0";
    }
    return s;
  }
  return "0.0";
}

bool parse_json(const std::string& text, JsonValue* out, std::string* error) {
  if (!out) return false;
  Parser p(text);
  return p.parse(out, error);
}

std::string dump_json(const JsonValue& value, int indent) {
  std::string out;
  dump_impl(out, value, indent, 0);
  return out;
}

}  // namespace rp::dashboard::workbench
