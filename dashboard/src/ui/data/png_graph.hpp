#pragma once

// What made a PNG, read from the API graph ComfyUI stores in its `prompt` text chunk.
// Qt-free, read-only and bounded: any bytes give an answer, whatever they hold.
//
// The rules are those of Rogue Play's reader, pipeline/src/assets/comfy/png_generation.py,
// with three differences: a link to the second output of a node that passes on a positive and
// a negative prompt (such as ControlNetApplyAdvanced) follows the negative one, a linked
// adapter strength is followed to its number, and a prompt that goes through
// ConditioningZeroOut is not read, because that node blanks it.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "core/json/json.hpp"

namespace rp::dashboard::png_graph {

enum class State {
  NotPng,
  None,        // no prompt chunk before the pixels
  Graph,       // the other fields of Summary are filled
  NotGraph,    // a prompt chunk that is not a ComfyUI graph
  Compressed,  // a compressed prompt chunk, which ComfyUI does not write
  Damaged,     // chunks that are cut off or fail their checksum
  TooLarge,
};

// Numbers are kept as written: a 64-bit seed does not fit a double. Empty = not found.
struct Adapter {
  std::string name;
  std::string model;  // strength on the model
  std::string clip;   // strength on the text encoder
  bool model_only = false;
};

struct Summary {
  State state = State::None;
  std::vector<std::string> checkpoints;
  std::vector<Adapter> adapters;
  std::string seed;                // the first seed in node order, links followed
  std::vector<std::string> seeds;  // every whole-number seed written on a sampler or noise node
  std::string steps, cfg, sampler, scheduler;  // of the first node that has steps
  std::vector<std::string> positive, negative;
  bool cut = false;  // a limit was reached, so something is missing or shortened
};

inline constexpr std::size_t kMaxChunk = 8 * 1024 * 1024;
inline constexpr std::size_t kMaxValues = 200'000;    // JSON values in one graph
inline constexpr std::size_t kMaxSteps = 100'000;     // links followed for one graph
inline constexpr std::size_t kMaxPrompt = 64 * 1024;  // bytes of one resolved prompt
inline constexpr std::size_t kMaxRead = 4 * 1024 * 1024;  // bytes copied to resolve all prompts
inline constexpr std::size_t kMaxKept = 256 * 1024;       // bytes of all text in one Summary
inline constexpr std::size_t kMaxListed = 256;            // entries in each of its lists
inline constexpr std::size_t kMaxId = 256;                // bytes of a node id that a link names
inline constexpr std::size_t kMaxName = 4096;             // bytes of a file name, the longest Linux path

namespace detail {

struct Value {
  enum class Kind { Null, Bool, Number, String, Array, Object };
  Kind kind = Kind::Null;
  std::string text;  // a string, or a number as written
  std::vector<Value> items;
  std::map<std::string, Value> members;

  const Value* find(const std::string& key) const {
    const auto it = members.find(key);
    return it == members.end() ? nullptr : &it->second;
  }
};

// The JSON that Python's json module writes, so NaN and Infinity too: ComfyUI marks a node
// that always runs again with NaN. They count as no value.
class Parser {
 public:
  explicit Parser(const std::string& text) : text_(text) {}

  bool parse(Value& out) {
    if (!value(out, 0)) return false;
    skip();
    return pos_ == text_.size();
  }
  bool too_many() const { return values_ > kMaxValues; }

 private:
  void skip() { json::json_detail::skip_ws(text_, pos_); }
  bool at(char c) const { return pos_ < text_.size() && text_[pos_] == c; }
  bool digit() const { return pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9'; }
  bool take(char c) {
    if (!at(c)) return false;
    ++pos_;
    return true;
  }
  bool word(std::string_view expected) {
    if (text_.compare(pos_, expected.size(), expected) != 0) return false;
    pos_ += expected.size();
    return true;
  }
  bool digits() {
    if (!digit()) return false;
    while (digit()) ++pos_;
    return true;
  }

  bool number(Value& out) {
    const std::size_t start = pos_;
    take('-');
    if (word("Infinity")) return true;
    if (!take('0') && !digits()) return false;
    if (take('.') && !digits()) return false;
    if (take('e') || take('E')) {
      if (!take('-')) take('+');
      if (!digits()) return false;
    }
    out.kind = Value::Kind::Number;
    out.text = text_.substr(start, pos_ - start);
    return true;
  }

  bool array(Value& out, int depth) {
    out.kind = Value::Kind::Array;
    ++pos_;
    skip();
    if (take(']')) return true;
    do {
      Value item;
      if (!value(item, depth + 1)) return false;
      out.items.push_back(std::move(item));
      skip();
    } while (take(','));
    return take(']');
  }

  bool object(Value& out, int depth) {
    out.kind = Value::Kind::Object;
    ++pos_;
    skip();
    if (take('}')) return true;
    do {
      skip();
      std::string key;
      if (!at('"') || !json::json_detail::parse_string(text_, pos_, key)) return false;
      skip();
      Value item;
      if (!take(':') || !value(item, depth + 1)) return false;
      out.members[std::move(key)] = std::move(item);
      skip();
    } while (take(','));
    return take('}');
  }

  bool value(Value& out, int depth) {
    if (depth > 200 || ++values_ > kMaxValues) return false;
    skip();
    if (pos_ >= text_.size()) return false;
    switch (text_[pos_]) {
      case '"':
        out.kind = Value::Kind::String;
        return json::json_detail::parse_string(text_, pos_, out.text);
      case '{': return object(out, depth);
      case '[': return array(out, depth);
      case 't': out.kind = Value::Kind::Bool; return word("true");
      case 'f': out.kind = Value::Kind::Bool; return word("false");
      case 'n': return word("null");
      case 'N': return word("NaN");
      case 'I': return word("Infinity");
      default: return number(out);
    }
  }

  const std::string& text_;
  std::size_t pos_ = 0;
  std::size_t values_ = 0;
};

using Kind = Value::Kind;

inline bool whole(const Value& v) {
  return v.kind == Kind::Number && v.text.find_first_of(".eE") == std::string::npos;
}

// Reads one parsed graph: node id -> {"class_type": ..., "inputs": {...}}.
class Reader {
 public:
  Reader(const Value& graph, Summary& out) : graph_(graph), out_(out) {}

  void read() {
    bool have_sampler = false;
    std::vector<const Value*> samplers;
    for (const auto& id : ordered_ids()) {
      const Value& node = *graph_.find(id);
      if (node.kind != Kind::Object) continue;
      const std::string& type = class_of(node);
      const bool samples = type == "KSampler" || type == "KSamplerAdvanced" ||
                           type == "SamplerCustom" || type == "SamplerCustomAdvanced";
      if (type == "CheckpointLoaderSimple" || type == "CheckpointLoader")
        add_unique(out_.checkpoints, scalar(node, "ckpt_name"));
      else if (type == "UNETLoader")
        add_unique(out_.checkpoints, scalar(node, "unet_name"));
      else if (type == "LoraLoader" || type == "LoraLoaderModelOnly")
        add_adapter(node, type == "LoraLoaderModelOnly");
      for (const char* key : {"seed", "noise_seed"}) {
        const Value* written = input(node, key);
        if (written && (samples || type == "RandomNoise") && whole(*written) &&
            fits(out_.seeds.size(), written->text.size()))
          out_.seeds.push_back(written->text);
        if (out_.seed.empty()) out_.seed = number(node, key);
      }
      if (samples) samplers.push_back(&node);
      if (have_sampler) continue;
      out_.steps = number(node, "steps");
      have_sampler = !out_.steps.empty();
      if (!have_sampler) continue;
      out_.cfg = number(node, "cfg");
      out_.sampler = name(node, "sampler_name");
      out_.scheduler = name(node, "scheduler");
    }
    // Last, so that a prompt which uses up the steps costs none of the settings.
    for (const Value* node : samplers) {
      add_unique(out_.positive, prompt_text(input(*node, "positive")));
      add_unique(out_.negative, prompt_text(input(*node, "negative")));
    }
  }

 private:
  static constexpr int kMaxDepth = 20;

  // Numeric ids by value, compared as text so that no id can overflow; other ids, such as
  // "57:3" inside a subgraph, come after them.
  std::vector<std::string> ordered_ids() const {
    const auto key = [](const std::string& id) {
      const bool numeric = !id.empty() && id.find_first_not_of("0123456789") == std::string::npos;
      const std::string digits =
          numeric ? id.substr(std::min(id.find_first_not_of('0'), id.size())) : "1073741824";
      return std::tuple(digits.size(), digits, numeric ? std::string() : id);
    };
    std::vector<std::string> ids;
    for (const auto& [id, node] : graph_.members) ids.push_back(id);
    std::stable_sort(ids.begin(), ids.end(), [&key](const std::string& a, const std::string& b) {
      return key(a) < key(b);
    });
    return ids;
  }

  // Not a copy: it can be megabytes long, and is asked for at every link.
  static const std::string& class_of(const Value& node) {
    static const std::string none;
    const Value* type = node.find("class_type");
    return type && type->kind == Kind::String ? type->text : none;
  }

  static const Value* input(const Value& node, const std::string& key) {
    const Value* inputs = node.find("inputs");
    return inputs ? inputs->find(key) : nullptr;
  }

  // The node a link `[node id, output]` names.
  const Value* linked(const Value* link) {
    if (!link || link->kind != Kind::Array || link->items.empty()) return nullptr;
    const Value& id = link->items.front();
    if (id.kind != Kind::String && id.kind != Kind::Number) return nullptr;
    if (!short_enough(id, kMaxId)) return nullptr;
    const Value* node = graph_.find(id.text);
    return node && node->kind == Kind::Object ? node : nullptr;
  }

  // Whether a text is short enough to compare or copy at every node that links to it.
  bool short_enough(const Value& value, std::size_t limit) {
    if (value.text.size() > limit) out_.cut = true;
    return value.text.size() <= limit;
  }

  bool step() {
    if (steps_ >= kMaxSteps) out_.cut = true;
    return steps_ < kMaxSteps && ++steps_;
  }

  // An input with its links followed through `value` or same-named inputs, or null.
  const Value* resolve(const Value* value, const std::string& key) {
    std::set<const Value*> seen;
    while (value && value->kind == Kind::Array) {
      const Value* node = linked(value);
      if (!node || !seen.insert(node).second || !step()) return nullptr;
      value = nullptr;
      for (const std::string& name : {std::string("value"), key, std::string("seed"),
                                      std::string("noise_seed")}) {
        if ((value = input(*node, name))) break;
      }
    }
    return value;
  }

  // Whether one more entry of `bytes` may be kept in a list that has `listed`.
  bool fits(std::size_t listed, std::size_t bytes) {
    if (listed >= kMaxListed || bytes > kMaxKept - kept_) {
      out_.cut = true;
      return false;
    }
    kept_ += bytes;
    return true;
  }
  void add_unique(std::vector<std::string>& values, const std::string& value) {
    if (!value.empty() && std::find(values.begin(), values.end(), value) == values.end() &&
        fits(values.size(), value.size()))
      values.push_back(value);
  }

  std::string number(const Value& node, const std::string& key) {
    const Value* value = resolve(input(node, key), key);
    return value && value->kind == Kind::Number && short_enough(*value, 64) ? value->text
                                                                            : std::string();
  }
  std::string name(const Value& node, const std::string& key) {
    const Value* value = resolve(input(node, key), key);
    return value && value->kind == Kind::String && short_enough(*value, 64) ? value->text
                                                                            : std::string();
  }
  std::string scalar(const Value& node, const std::string& key) {
    const Value* value = resolve(input(node, key), key);
    const bool text = value && (value->kind == Kind::String || value->kind == Kind::Number);
    return text && short_enough(*value, kMaxName) ? value->text : std::string();
  }

  void add_adapter(const Value& node, bool model_only) {
    Adapter next{scalar(node, "lora_name"), scalar(node, "strength_model"),
                 model_only ? std::string() : scalar(node, "strength_clip"), model_only};
    for (const Adapter& a : out_.adapters) {
      if (std::tie(a.name, a.model, a.clip, a.model_only) ==
          std::tie(next.name, next.model, next.clip, next.model_only))
        return;
    }
    if (fits(out_.adapters.size(), next.name.size() + next.model.size() + next.clip.size()))
      out_.adapters.push_back(std::move(next));
  }

  std::string prompt_text(const Value* link) {
    std::string out;
    conditioning(out, link, 0);
    return out;
  }

  // Appends into one buffer, so a node used many times over costs no more than the limits.
  void append(std::string& out, const std::string& text) {
    std::size_t room = std::min(kMaxPrompt - out.size(), kMaxRead - read_);
    if (text.size() <= room) {
      out += text;
      read_ += text.size();
      return;
    }
    out_.cut = true;
    read_ += room;
    while (room > 0 && (static_cast<unsigned char>(text[room]) & 0xC0) == 0x80) --room;
    out.append(text, 0, room);
  }

  // Follows a link of a prompt, unless it leads back to a node being read.
  template <typename Read>
  void follow(const Value* link, int depth, Read read) {
    const Value* node = linked(link);
    if (!node || std::find(path_.begin(), path_.end(), node) != path_.end()) return;
    if (depth > kMaxDepth) out_.cut = true;
    if (depth > kMaxDepth || !step()) return;
    path_.push_back(node);
    read(*node, class_of(*node));
    path_.pop_back();
  }

  void conditioning(std::string& out, const Value* link, int depth) {
    follow(link, depth, [&](const Value& node, const std::string& type) {
      conditioning_of(out, node, type, link->items.size() > 1 && link->items[1].text == "1", depth);
    });
  }

  void conditioning_of(std::string& out, const Value& node, const std::string& type, bool second,
                       int depth) {
    if (type.rfind("CLIPTextEncode", 0) == 0) {
      for (const char* key : {"text", "text_g", "text_l"}) {
        if (const Value* value = input(node, key)) return string(out, value, depth + 1);
      }
      return;
    }
    if (type == "ConditioningConcat" || type == "ConditioningCombine") {
      const std::size_t start = out.size();
      for (const char* key :
           {"conditioning_to", "conditioning_from", "conditioning_1", "conditioning_2"}) {
        const std::size_t before = out.size();
        if (before > start) append(out, " ");
        const std::size_t joined = out.size();
        conditioning(out, input(node, key), depth + 1);
        if (out.size() == joined) out.resize(before);
      }
      return;
    }
    if (type == "ConditioningZeroOut") return;
    // A node that passes on both prompts gives the negative one as its second output.
    const bool negative = second && input(node, "positive") && input(node, "negative");
    for (const char* key : {"conditioning", negative ? "negative" : "positive", "negative"}) {
      if (const Value* value = input(node, key)) return conditioning(out, value, depth + 1);
    }
  }

  void string(std::string& out, const Value* value, int depth) {
    if (value && value->kind == Kind::String) return append(out, value->text);
    follow(value, depth, [&](const Value& node, const std::string& type) {
      if (type == "PrimitiveStringMultiline" || type == "PrimitiveString")
        return string(out, input(node, "value"), depth + 1);
      if (type != "StringConcatenate") return;
      string(out, input(node, "string_a"), depth + 1);
      const Value* delimiter = input(node, "delimiter");
      if (delimiter && delimiter->kind == Kind::String) append(out, delimiter->text);
      string(out, input(node, "string_b"), depth + 1);
    });
  }

  const Value& graph_;
  Summary& out_;
  std::size_t steps_ = 0;
  std::size_t read_ = 0;  // against kMaxRead
  std::size_t kept_ = 0;  // against kMaxKept
  std::vector<const Value*> path_;  // prompt nodes being read, outermost first
};

inline std::uint32_t big_endian(std::string_view bytes) {
  std::uint32_t out = 0;
  for (std::size_t i = 0; i < 4; ++i) out = (out << 8) | static_cast<unsigned char>(bytes[i]);
  return out;
}

// The checksum a PNG chunk carries, over its type and data.
inline std::uint32_t crc32(std::string_view bytes) {
  static const auto table = [] {
    std::array<std::uint32_t, 256> out{};
    for (std::uint32_t i = 0; i < 256; ++i) {
      std::uint32_t c = i;
      for (int bit = 0; bit < 8; ++bit) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      out[i] = c;
    }
    return out;
  }();
  std::uint32_t crc = 0xFFFFFFFFu;
  for (const char c : bytes) crc = table[(crc ^ static_cast<unsigned char>(c)) & 0xFF] ^ (crc >> 8);
  return crc ^ 0xFFFFFFFFu;
}

inline std::string latin1_to_utf8(std::string_view raw) {
  std::string out;
  out.reserve(raw.size());
  for (const char c : raw) json::json_detail::encode_utf8(out, static_cast<unsigned char>(c));
  return out;
}

// The text after an iTXt keyword: compression flag and method, language, translated keyword.
inline State international_text(std::string_view rest, std::string& text) {
  if (rest.size() < 2) return State::Damaged;
  if (rest[0] != 0) return State::Compressed;
  const std::size_t language = rest.find('\0', 2);
  const std::size_t keyword =
      language == std::string_view::npos ? language : rest.find('\0', language + 1);
  if (keyword == std::string_view::npos) return State::Damaged;
  text = std::string(rest.substr(keyword + 1));
  return State::Graph;
}

// Finds the prompt chunk. Like the Python reader, looks no further than the pixels, and the
// last one wins. State::Graph means that `text` holds it, not that it is a graph.
inline State prompt_chunk(std::string_view png, std::string& text) {
  constexpr std::string_view kSignature("\x89PNG\r\n\x1a\n", 8);
  constexpr std::string_view kKeyword("prompt\0", 7);
  if (png.substr(0, kSignature.size()) != kSignature) return State::NotPng;
  png.remove_prefix(kSignature.size());
  State state = State::None;
  while (png.size() >= 8) {
    const std::size_t length = big_endian(png);
    const std::string_view type = png.substr(4, 4);
    if (type == "IDAT" || type == "IEND") return state;
    if (png.size() < 12 || length > png.size() - 12) return State::Damaged;
    const std::string_view data = png.substr(8, length);
    const bool is_text = type == "tEXt" || type == "zTXt" || type == "iTXt";
    if (is_text && data.substr(0, kKeyword.size()) == kKeyword) {
      const std::string_view rest = data.substr(kKeyword.size());
      if (length > kMaxChunk) {
        state = State::TooLarge;
      } else if (crc32(png.substr(4, length + 4)) != big_endian(png.substr(length + 8))) {
        state = State::Damaged;
      } else if (type == "zTXt") {
        state = State::Compressed;
      } else if (type == "iTXt") {
        state = international_text(rest, text);
      } else {
        text = latin1_to_utf8(rest);
        state = State::Graph;
      }
    }
    png.remove_prefix(length + 12);
  }
  return State::Damaged;
}

}  // namespace detail

inline Summary read(std::string_view png) {
  Summary out;
  std::string text;
  out.state = detail::prompt_chunk(png, text);
  if (out.state != State::Graph) return out;
  detail::Value graph;
  detail::Parser parser(text);
  const bool parsed = parser.parse(graph);
  const bool has_node = std::any_of(graph.members.begin(), graph.members.end(), [](const auto& m) {
    return m.second.find("class_type") != nullptr;
  });
  if (parsed && has_node) detail::Reader(graph, out).read();
  else out.state = parser.too_many() ? State::TooLarge : State::NotGraph;
  return out;
}

}  // namespace rp::dashboard::png_graph
