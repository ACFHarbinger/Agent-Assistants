#pragma once

#include "player_session.hpp"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <locale>
#include <sstream>
#include "shortcuts.hpp"

namespace rp::dashboard::extract {

namespace detail_player_session {


// Minimal dependency-free JSON helpers (for PlayerSession persistence).
inline std::string json_escape(std::string_view s) {
  std::string out;
  out.reserve(s.size() + 4);
  out.push_back('"');
  for (unsigned char c : s) {
    switch (c) {
      case '"':
        out += "\\\"";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\b':
        out += "\\b";
        break;
      case '\f':
        out += "\\f";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        if (c < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(c));
          out += buf;
        } else {
          out.push_back(static_cast<char>(c));
        }
        break;
    }
  }
  out.push_back('"');
  return out;
}

inline void write_opt_i64(std::ostringstream& os, const std::optional<int64_t>& v) {
  if (v.has_value()) {
    os << *v;
  } else {
    os << "null";
  }
}

inline void write_video_json(std::ostringstream& os, const PerVideoConfig& c) {
  os << "{"
     << "\"path\":" << json_escape(c.path) << ","
     << "\"title\":" << json_escape(c.title) << ","
     << "\"current_ms\":" << c.current_ms << ","
     << "\"duration_ms\":" << c.duration_ms << ","
     << "\"fps\":" << c.fps << ","
     << "\"start_ms\":";
  write_opt_i64(os, c.start_ms);
  os << ",\"end_ms\":";
  write_opt_i64(os, c.end_ms);
  os << ",\"ab_a_ms\":";
  write_opt_i64(os, c.ab_loop.a_ms);
  os << ",\"ab_b_ms\":";
  write_opt_i64(os, c.ab_loop.b_ms);
  os << ",\"ab_enabled\":" << (c.ab_loop.enabled ? "true" : "false") << ","
     << "\"speed\":" << c.speed << ","
     << "\"volume\":" << c.volume << ","
     << "\"muted\":" << (c.muted ? "true" : "false") << ","
     << "\"cuts\":[";
  for (size_t i = 0; i < c.cuts.size(); ++i) {
    if (i > 0) os << ",";
    os << "[" << c.cuts[i].start_ms << "," << c.cuts[i].end_ms << "]";
  }
  os << "],\"tags\":[";
  for (size_t i = 0; i < c.tags.size(); ++i) {
    if (i > 0) os << ",";
    os << "{\"label\":" << json_escape(c.tags[i].label)
       << ",\"time_ms\":" << c.tags[i].time_ms << "}";
  }
  os << "]}";
}

// Lightweight recursive-descent JSON parser.
struct JsonValue {
  enum class Type { Null, Bool, Number, String, Array, Object };
  Type type = Type::Null;
  bool bool_val = false;
  double num_val = 0.0;
  std::string str_val;
  std::vector<JsonValue> arr_val;
  std::vector<std::pair<std::string, JsonValue>> obj_val;

  const JsonValue* find(std::string_view key) const {
    if (type != Type::Object) return nullptr;
    for (const auto& kv : obj_val) {
      if (kv.first == key) return &kv.second;
    }
    return nullptr;
  }
};

class JsonParser {
 public:
  explicit JsonParser(std::string_view src) : src_(src) {}

  bool parse(JsonValue& out) {
    skip_ws();
    if (!parse_value(out)) return false;
    skip_ws();
    return pos_ == src_.size();
  }

 private:
  void skip_ws() {
    while (pos_ < src_.size() &&
           std::isspace(static_cast<unsigned char>(src_[pos_]))) {
      ++pos_;
    }
  }

  bool consume(char c) {
    skip_ws();
    if (pos_ < src_.size() && src_[pos_] == c) {
      ++pos_;
      return true;
    }
    return false;
  }

  bool parse_value(JsonValue& out) {
    skip_ws();
    if (pos_ >= src_.size()) return false;
    char c = src_[pos_];
    if (c == '{') return parse_object(out);
    if (c == '[') return parse_array(out);
    if (c == '"') {
      out.type = JsonValue::Type::String;
      return parse_string(out.str_val);
    }
    if (c == 't' && src_.substr(pos_, 4) == "true") {
      pos_ += 4;
      out.type = JsonValue::Type::Bool;
      out.bool_val = true;
      return true;
    }
    if (c == 'f' && src_.substr(pos_, 5) == "false") {
      pos_ += 5;
      out.type = JsonValue::Type::Bool;
      out.bool_val = false;
      return true;
    }
    if (c == 'n' && src_.substr(pos_, 4) == "null") {
      pos_ += 4;
      out.type = JsonValue::Type::Null;
      return true;
    }
    if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
      return parse_number(out);
    }
    return false;
  }

  bool parse_string(std::string& out) {
    if (pos_ >= src_.size() || src_[pos_] != '"') return false;
    ++pos_;
    out.clear();
    while (pos_ < src_.size()) {
      char c = src_[pos_++];
      if (c == '"') return true;
      if (c == '\\') {
        if (pos_ >= src_.size()) return false;
        char esc = src_[pos_++];
        switch (esc) {
          case '"': out.push_back('"'); break;
          case '\\': out.push_back('\\'); break;
          case '/': out.push_back('/'); break;
          case 'b': out.push_back('\b'); break;
          case 'f': out.push_back('\f'); break;
          case 'n': out.push_back('\n'); break;
          case 'r': out.push_back('\r'); break;
          case 't': out.push_back('\t'); break;
          case 'u': {
            if (pos_ + 4 > src_.size()) return false;
            unsigned int code = 0;
            for (int i = 0; i < 4; ++i) {
              char h = src_[pos_++];
              code <<= 4;
              if (h >= '0' && h <= '9') code |= static_cast<unsigned int>(h - '0');
              else if (h >= 'a' && h <= 'f') code |= static_cast<unsigned int>(h - 'a' + 10);
              else if (h >= 'A' && h <= 'F') code |= static_cast<unsigned int>(h - 'A' + 10);
              else return false;
            }
            if (code < 0x80) {
              out.push_back(static_cast<char>(code));
            } else {
              out.push_back('?');
            }
            break;
          }
          default: return false;
        }
      } else {
        out.push_back(c);
      }
    }
    return false;
  }

  bool parse_number(JsonValue& out) {
    const size_t start = pos_;
    if (src_[pos_] == '-') ++pos_;
    while (pos_ < src_.size() &&
           (std::isdigit(static_cast<unsigned char>(src_[pos_])) || src_[pos_] == '.' ||
            src_[pos_] == 'e' || src_[pos_] == 'E' || src_[pos_] == '+' ||
            src_[pos_] == '-')) {
      ++pos_;
    }
    std::string token(src_.substr(start, pos_ - start));
    double v = 0.0;
    const auto res = std::from_chars(token.data(), token.data() + token.size(), v);
    if (res.ec != std::errc{} || res.ptr != token.data() + token.size() || !std::isfinite(v)) {
      return false;
    }
    out.type = JsonValue::Type::Number;
    out.num_val = v;
    return true;
  }

  bool parse_array(JsonValue& out) {
    if (!consume('[')) return false;
    out.type = JsonValue::Type::Array;
    if (consume(']')) return true;
    while (true) {
      JsonValue elem;
      if (!parse_value(elem)) return false;
      out.arr_val.push_back(std::move(elem));
      if (consume(']')) return true;
      if (!consume(',')) return false;
    }
  }

  bool parse_object(JsonValue& out) {
    if (!consume('{')) return false;
    out.type = JsonValue::Type::Object;
    if (consume('}')) return true;
    while (true) {
      skip_ws();
      std::string key;
      if (!parse_string(key)) return false;
      if (!consume(':')) return false;
      JsonValue val;
      if (!parse_value(val)) return false;
      out.obj_val.emplace_back(std::move(key), std::move(val));
      if (consume('}')) return true;
      if (!consume(',')) return false;
    }
  }

  std::string_view src_;
  size_t pos_ = 0;
};

inline std::optional<int64_t> read_opt_i64(const JsonValue* v) {
  if (!v || v->type != JsonValue::Type::Number) return std::nullopt;
  return static_cast<int64_t>(std::llround(v->num_val));
}

inline PerVideoConfig video_from_json(const JsonValue& j) {
  PerVideoConfig c;
  if (auto* v = j.find("path"); v && v->type == JsonValue::Type::String) {
    c.path = v->str_val;
  }
  if (auto* v = j.find("title"); v && v->type == JsonValue::Type::String && !v->str_val.empty()) {
    c.title = v->str_val;
  } else {
    c.title = PlayerSession::basename_of(c.path);
  }
  if (auto v = read_opt_i64(j.find("current_ms"))) c.current_ms = std::max<int64_t>(0, *v);
  if (auto v = read_opt_i64(j.find("duration_ms"))) c.duration_ms = std::max<int64_t>(0, *v);
  if (auto* v = j.find("fps"); v && v->type == JsonValue::Type::Number && v->num_val > 0.0) {
    c.fps = v->num_val;
  }
  c.start_ms = read_opt_i64(j.find("start_ms"));
  c.end_ms = read_opt_i64(j.find("end_ms"));
  c.ab_loop.a_ms = read_opt_i64(j.find("ab_a_ms"));
  c.ab_loop.b_ms = read_opt_i64(j.find("ab_b_ms"));
  if (auto* v = j.find("ab_enabled"); v && v->type == JsonValue::Type::Bool) {
    c.ab_loop.enabled = v->bool_val;
  }
  if (auto* v = j.find("speed"); v && v->type == JsonValue::Type::Number) {
    c.speed = clamp_playback_speed(v->num_val);
  }
  if (auto v = read_opt_i64(j.find("volume"))) {
    c.volume = static_cast<int>(std::clamp<int64_t>(*v, 0, 100));
  }
  if (auto* v = j.find("muted"); v && v->type == JsonValue::Type::Bool) {
    c.muted = v->bool_val;
  }
  if (auto* arr = j.find("cuts"); arr && arr->type == JsonValue::Type::Array) {
    for (const auto& item : arr->arr_val) {
      if (item.type == JsonValue::Type::Array && item.arr_val.size() == 2 &&
          item.arr_val[0].type == JsonValue::Type::Number &&
          item.arr_val[1].type == JsonValue::Type::Number) {
        const int64_t a = static_cast<int64_t>(std::llround(item.arr_val[0].num_val));
        const int64_t b = static_cast<int64_t>(std::llround(item.arr_val[1].num_val));
        if (b > a && a >= 0) {
          c.cuts.push_back(CutRange{a, b});
        }
      }
    }
  }
  if (auto* arr = j.find("tags"); arr && arr->type == JsonValue::Type::Array) {
    for (const auto& item : arr->arr_val) {
      if (item.type == JsonValue::Type::Object) {
        auto* lbl = item.find("label");
        auto t = read_opt_i64(item.find("time_ms"));
        if (lbl && lbl->type == JsonValue::Type::String && t && *t >= 0) {
          c.tags.push_back(TimelineTag{lbl->str_val, *t});
        }
      }
    }
  }
  return c;
}


}  // namespace detail_player_session

}  // namespace rp::dashboard::extract
