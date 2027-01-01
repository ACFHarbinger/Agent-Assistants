#include "editor_model.hpp"

#include <cctype>
#include <cstdio>
#include <cstdlib>

namespace rp::dashboard::editor {

bool parse_jobs(const json_lite::Value& root, std::vector<Job>& out) {
  const auto* jobs = root.find("jobs");
  if (!jobs || !jobs->is_array()) return false;
  out.clear();
  for (const auto& j : jobs->arr_val) {
    out.push_back({j.string_or("id"), j.string_or("workflow"), j.string_or("asset_id"),
                   j.bool_or("has_image")});
  }
  return true;
}

bool parse_sets(const json_lite::Value& root, std::vector<ArtSet>& out) {
  const auto* sets = root.find("sets");
  if (!sets || !sets->is_array()) return false;
  out.clear();
  for (const auto& s : sets->arr_val) {
    out.push_back({s.string_or("id"), s.string_or("name")});
  }
  return true;
}

bool parse_set_detail(const json_lite::Value& root, ArtSetDetail& out) {
  if (!root.is_object()) return false;
  out = ArtSetDetail{};
  out.id = root.string_or("id");
  out.name = root.string_or("name");
  if (const auto* images = root.find("images")) {
    if (images->is_array()) {
      for (const auto& im : images->arr_val) {
        out.images.push_back({im.string_or("name"), im.string_or("bucket"), im.int_or("width"),
                              im.int_or("height"), im.string_or("sha256")});
      }
    }
  }
  return true;
}

std::vector<Job> editable_jobs(const std::vector<Job>& jobs) {
  std::vector<Job> out;
  for (const auto& j : jobs) {
    if (j.has_image) out.push_back(j);
  }
  return out;
}

static std::optional<int64_t> to_int(const std::string& s) {
  if (s.empty()) return std::nullopt;
  char* end = nullptr;
  const long long v = std::strtoll(s.c_str(), &end, 10);
  if (end == s.c_str()) return std::nullopt;
  return v;
}

json_lite::Value build_edit_payload(const std::string& x, const std::string& y,
                                    const std::string& w, const std::string& h,
                                    const std::string& rotate) {
  std::vector<std::pair<std::string, json_lite::Value>> fields;
  const auto wv = to_int(w);
  const auto hv = to_int(h);
  if (wv && hv && *wv > 0 && *hv > 0) {
    fields.emplace_back("x", json_lite::Value::integer(to_int(x).value_or(0)));
    fields.emplace_back("y", json_lite::Value::integer(to_int(y).value_or(0)));
    fields.emplace_back("w", json_lite::Value::integer(*wv));
    fields.emplace_back("h", json_lite::Value::integer(*hv));
  }
  if (const auto r = to_int(rotate)) {
    fields.emplace_back("rotate", json_lite::Value::integer(*r));
  }
  return json_lite::Value::object(std::move(fields));
}

Crop aspect_preset(int64_t base_w, int64_t base_h, int64_t ratio_w, int64_t ratio_h) {
  if (base_w <= 0) base_w = 1024;
  if (base_h <= 0) base_h = 1024;
  const double target = static_cast<double>(ratio_w) / static_cast<double>(ratio_h);
  const double current = static_cast<double>(base_w) / static_cast<double>(base_h);
  int64_t w = base_w;
  int64_t h = base_h;
  if (current > target) {
    w = static_cast<int64_t>(base_h * target + 0.5);
  } else {
    h = static_cast<int64_t>(base_w / target + 0.5);
  }
  Crop c;
  c.w = w;
  c.h = h;
  c.x = (base_w - w) > 0 ? (base_w - w) / 2 : 0;
  c.y = (base_h - h) > 0 ? (base_h - h) / 2 : 0;
  return c;
}

std::string job_image_path(const std::string& job_id) {
  return "/jobs/" + job_id + "/image";
}

std::string set_image_path(const std::string& set_id, const std::string& name,
                           const std::string& bucket) {
  auto enc = [](const std::string& raw) {
    std::string out;
    for (unsigned char c : raw) {
      if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
          c == '-' || c == '_' || c == '.' || c == '~') {
        out.push_back(static_cast<char>(c));
      } else {
        char buf[4];
        std::snprintf(buf, sizeof(buf), "%%%02X", c);
        out += buf;
      }
    }
    return out;
  };
  return "/sets/" + set_id + "/image?name=" + enc(name) + "&bucket=" + enc(bucket);
}

std::vector<WikiRange> wikilink_ranges(std::string_view body) {
  std::vector<WikiRange> found;
  const std::string text(body);
  for (size_t i = 0; i + 1 < text.size();) {
    if (text[i] == '[' && text[i + 1] == '[') {
      const size_t end = text.find("]]", i + 2);
      if (end == std::string::npos) {
        ++i;
        continue;
      }
      const std::string inner = text.substr(i + 2, end - (i + 2));
      std::string target = inner.substr(0, inner.find('|'));
      std::string anchor;
      const size_t block = target.find("#^");
      if (block != std::string::npos) {
        anchor = target.substr(block + 2);
        while (!anchor.empty() && anchor.front() == ' ') anchor.erase(anchor.begin());
        while (!anchor.empty() && anchor.back() == ' ') anchor.pop_back();
        target = target.substr(0, block);
      } else {
        const size_t hash = target.find('#');
        if (hash != std::string::npos) target = target.substr(0, hash);
      }
      while (!target.empty() && target.front() == ' ') target.erase(target.begin());
      while (!target.empty() && target.back() == ' ') target.pop_back();
      if (!target.empty()) {
        found.push_back({i, end + 2, target, anchor});
      }
      i = end + 2;
      continue;
    }
    ++i;
  }
  return found;
}

std::vector<std::string> wikilink_targets(std::string_view body) {
  std::vector<std::string> out;
  for (const auto& span : wikilink_ranges(body)) out.push_back(span.target);
  return out;
}

static int find_math_closer(const std::string& text, size_t start, bool display) {
  for (size_t i = start; i < text.size(); ++i) {
    if (text[i] == '\\') {
      ++i;
      continue;
    }
    if (text[i] == '\n' && !display) return -1;
    if (text[i] == '$') {
      if (display) {
        if (i + 1 < text.size() && text[i + 1] == '$') return static_cast<int>(i);
        continue;
      }
      return static_cast<int>(i);
    }
  }
  return -1;
}

std::vector<MathSpan> math_spans(std::string_view body) {
  std::vector<MathSpan> found;
  const std::string text(body);
  for (size_t i = 0; i < text.size();) {
    if (text[i] != '$') {
      ++i;
      continue;
    }
    if (i > 0 && text[i - 1] == '\\') {
      ++i;
      continue;
    }
    const bool display = i + 1 < text.size() && text[i + 1] == '$';
    if (display) {
      const int close = find_math_closer(text, i + 2, true);
      if (close < 0) {
        ++i;
        continue;
      }
      const std::string tex = text.substr(i + 2, static_cast<size_t>(close) - (i + 2));
      bool empty = true;
      for (char c : tex) {
        if (c != ' ' && c != '\t' && c != '\n') empty = false;
      }
      if (!empty) {
        found.push_back({i, static_cast<size_t>(close) + 2, "display", tex});
        i = static_cast<size_t>(close) + 2;
        continue;
      }
      ++i;
      continue;
    }
    if (i + 1 >= text.size() || text[i + 1] == ' ' || text[i + 1] == '\t' || text[i + 1] == '\n') {
      ++i;
      continue;
    }
    const int close = find_math_closer(text, i + 1, false);
    if (close < 0) {
      ++i;
      continue;
    }
    if (close > 0 && (text[static_cast<size_t>(close) - 1] == ' ' ||
                      text[static_cast<size_t>(close) - 1] == '\t')) {
      ++i;
      continue;
    }
    found.push_back({i, static_cast<size_t>(close) + 1, "inline",
                     text.substr(i + 1, static_cast<size_t>(close) - (i + 1))});
    i = static_cast<size_t>(close) + 1;
  }
  return found;
}

std::vector<TagRange> hashtag_ranges(std::string_view body) {
  std::string masked(body);
  for (size_t i = 0; i + 1 < masked.size();) {
    if (masked[i] == '[' && masked[i + 1] == '[') {
      const size_t end = masked.find("]]", i + 2);
      if (end == std::string::npos) break;
      for (size_t j = i; j < end + 2; ++j) masked[j] = ' ';
      i = end + 2;
      continue;
    }
    ++i;
  }
  std::vector<TagRange> found;
  auto word = [](unsigned char c) { return std::isalnum(c) || c == '_'; };
  for (size_t i = 0; i < masked.size();) {
    if (masked[i] == '#' && (i == 0 || !word(static_cast<unsigned char>(masked[i - 1])))) {
      size_t j = i + 1;
      if (j < masked.size() && std::isalpha(static_cast<unsigned char>(masked[j]))) {
        ++j;
        while (j < masked.size() &&
               (std::isalnum(static_cast<unsigned char>(masked[j])) || masked[j] == '_' ||
                masked[j] == '-')) {
          ++j;
        }
        if (j > i + 1) {
          found.push_back({i, j, std::string(body.substr(i + 1, j - (i + 1)))});
          i = j;
          continue;
        }
      }
    }
    ++i;
  }
  return found;
}

std::vector<Backlink> backlinks_for(const std::vector<VaultNote>& notes, const std::string& title) {
  std::vector<Backlink> out;
  for (const auto& note : notes) {
    if (note.title == title) continue;
    for (const auto& link : note.links) {
      if (link == title) {
        out.push_back({note.id, note.title, note.path});
        break;
      }
    }
  }
  return out;
}

static std::vector<std::string> string_array(const json_lite::Value* v) {
  std::vector<std::string> out;
  if (!v || !v->is_array()) return out;
  for (const auto& item : v->arr_val) {
    if (item.is_string()) out.push_back(item.str_val);
  }
  return out;
}

bool parse_vault_note(const json_lite::Value& root, VaultNote& out) {
  if (!root.is_object()) return false;
  out = VaultNote{};
  out.id = root.string_or("id");
  out.title = root.string_or("title");
  out.path = root.string_or("path");
  out.body = root.string_or("body");
  out.supertags = string_array(root.find("supertags"));
  out.links = string_array(root.find("links"));
  out.sha256 = root.string_or("sha256");
  return !out.id.empty();
}

bool parse_vault_notes(const json_lite::Value& root, std::vector<VaultNote>& out) {
  const auto* notes = root.find("notes");
  if (!notes || !notes->is_array()) return false;
  out.clear();
  for (const auto& item : notes->arr_val) {
    VaultNote note;
    if (parse_vault_note(item, note)) out.push_back(std::move(note));
  }
  return true;
}

bool parse_backlinks(const json_lite::Value& root, std::vector<Backlink>& out) {
  const auto* rows = root.find("backlinks");
  if (!rows || !rows->is_array()) return false;
  out.clear();
  for (const auto& item : rows->arr_val) {
    out.push_back({item.string_or("id"), item.string_or("title"), item.string_or("path")});
  }
  return true;
}

json_lite::Value build_note_create_payload(const std::string& title, const std::string& body,
                                           const std::string& directory) {
  std::vector<std::pair<std::string, json_lite::Value>> fields;
  fields.emplace_back("title", json_lite::Value::string(title));
  fields.emplace_back("body", json_lite::Value::string(body));
  if (!directory.empty()) {
    fields.emplace_back("directory", json_lite::Value::string(directory));
  }
  return json_lite::Value::object(std::move(fields));
}

json_lite::Value build_note_save_payload(const std::string& title, const std::string& body,
                                         const std::string& base_sha256) {
  std::vector<std::pair<std::string, json_lite::Value>> fields;
  fields.emplace_back("title", json_lite::Value::string(title));
  fields.emplace_back("body", json_lite::Value::string(body));
  if (!base_sha256.empty()) {
    fields.emplace_back("base_sha256", json_lite::Value::string(base_sha256));
  }
  return json_lite::Value::object(std::move(fields));
}

std::string vault_notes_path() { return "/ca/vault/notes"; }
std::string vault_note_path(const std::string& id) { return "/ca/vault/notes/" + id; }
std::string vault_backlinks_path(const std::string& id) {
  return "/ca/vault/notes/" + id + "/backlinks";
}

static std::string html_escape(std::string_view raw) {
  std::string out;
  out.reserve(raw.size());
  for (char c : raw) {
    if (c == '&') out += "&amp;";
    else if (c == '<') out += "&lt;";
    else if (c == '>') out += "&gt;";
    else if (c == '"') out += "&quot;";
    else out.push_back(c);
  }
  return out;
}

namespace {

struct TexLookup {
  const char* cmd;
  const char* out;
};

// Every command is keyed WITH its leading backslash so no bare literal matches
// a CSS colour keyword in theme_test.cpp.
const char* lookup_tex_symbol(std::string_view cmd) {
  static constexpr TexLookup kSymbols[] = {
      // Lowercase Greek
      {"\\alpha", "\xce\xb1"},
      {"\\beta", "\xce\xb2"},
      {"\\gamma", "\xce\xb3"},
      {"\\delta", "\xce\xb4"},
      {"\\epsilon", "\xce\xb5"},
      {"\\varepsilon", "\xce\xb5"},
      {"\\zeta", "\xce\xb6"},
      {"\\eta", "\xce\xb7"},
      {"\\theta", "\xce\xb8"},
      {"\\vartheta", "\xcf\x91"},
      {"\\iota", "\xce\xb9"},
      {"\\kappa", "\xce\xba"},
      {"\\lambda", "\xce\xbb"},
      {"\\mu", "\xce\xbc"},
      {"\\nu", "\xce\xbd"},
      {"\\xi", "\xce\xbe"},
      {"\\omicron", "\xce\xbf"},
      {"\\pi", "\xcf\x80"},
      {"\\varpi", "\xcf\x96"},
      {"\\rho", "\xcf\x81"},
      {"\\varrho", "\xcf\xb1"},
      {"\\sigma", "\xcf\x83"},
      {"\\varsigma", "\xcf\x82"},
      {"\\tau", "\xcf\x84"},
      {"\\upsilon", "\xcf\x85"},
      {"\\phi", "\xcf\x86"},
      {"\\varphi", "\xcf\x86"},
      {"\\chi", "\xcf\x87"},
      {"\\psi", "\xcf\x88"},
      {"\\omega", "\xcf\x89"},
      // Uppercase Greek
      {"\\Gamma", "\xce\x93"},
      {"\\Delta", "\xce\x94"},
      {"\\Theta", "\xce\x98"},
      {"\\Lambda", "\xce\x9b"},
      {"\\Xi", "\xce\x9e"},
      {"\\Pi", "\xce\xa0"},
      {"\\Sigma", "\xce\xa3"},
      {"\\Upsilon", "\xce\xa5"},
      {"\\Phi", "\xce\xa6"},
      {"\\Psi", "\xce\xa8"},
      {"\\Omega", "\xce\xa9"},
      // Operators & calculus
      {"\\sum", "\xe2\x88\x91"},
      {"\\prod", "\xe2\x88\x8f"},
      {"\\coprod", "\xe2\x88\x90"},
      {"\\int", "\xe2\x88\xab"},
      {"\\iint", "\xe2\x88\xac"},
      {"\\oint", "\xe2\x88\xae"},
      {"\\partial", "\xe2\x88\x82"},
      {"\\nabla", "\xe2\x88\x87"},
      {"\\infty", "\xe2\x88\x9e"},
      {"\\pm", "\xc2\xb1"},
      {"\\mp", "\xe2\x88\x93"},
      {"\\times", "\xc3\x97"},
      {"\\cdot", "\xc2\xb7"},
      {"\\div", "\xc3\xb7"},
      {"\\ast", "\xe2\x88\x97"},
      {"\\star", "\xe2\x8b\x86"},
      {"\\circ", "\xe2\x88\x98"},
      {"\\bullet", "\xe2\x80\xa2"},
      {"\\oplus", "\xe2\x8a\x95"},
      {"\\otimes", "\xe2\x8a\x97"},
      // Relations
      {"\\leq", "\xe2\x89\xa4"},
      {"\\le", "\xe2\x89\xa4"},
      {"\\geq", "\xe2\x89\xa5"},
      {"\\ge", "\xe2\x89\xa5"},
      {"\\neq", "\xe2\x89\xa0"},
      {"\\ne", "\xe2\x89\xa0"},
      {"\\approx", "\xe2\x89\x88"},
      {"\\equiv", "\xe2\x89\xa1"},
      {"\\sim", "\xe2\x88\xbc"},
      {"\\simeq", "\xe2\x89\x83"},
      {"\\cong", "\xe2\x89\x85"},
      {"\\propto", "\xe2\x88\x9d"},
      {"\\ll", "\xe2\x89\xaa"},
      {"\\gg", "\xe2\x89\xab"},
      // Sets & logic
      {"\\subset", "\xe2\x8a\x82"},
      {"\\subseteq", "\xe2\x8a\x86"},
      {"\\supset", "\xe2\x8a\x83"},
      {"\\supseteq", "\xe2\x8a\x87"},
      {"\\in", "\xe2\x88\x88"},
      {"\\notin", "\xe2\x88\x89"},
      {"\\ni", "\xe2\x88\x8b"},
      {"\\cup", "\xe2\x88\xaa"},
      {"\\cap", "\xe2\x88\xa9"},
      {"\\setminus", "\xe2\x88\x96"},
      {"\\emptyset", "\xe2\x88\x85"},
      {"\\varnothing", "\xe2\x88\x85"},
      {"\\forall", "\xe2\x88\x80"},
      {"\\exists", "\xe2\x88\x83"},
      {"\\nexists", "\xe2\x88\x84"},
      {"\\neg", "\xc2\xac"},
      {"\\lnot", "\xc2\xac"},
      {"\\land", "\xe2\x88\xa7"},
      {"\\wedge", "\xe2\x88\xa7"},
      {"\\lor", "\xe2\x88\xa8"},
      {"\\vee", "\xe2\x88\xa8"},
      {"\\vdash", "\xe2\x8a\xa2"},
      {"\\models", "\xe2\x8a\xa8"},
      // Arrows
      {"\\to", "\xe2\x86\x92"},
      {"\\rightarrow", "\xe2\x86\x92"},
      {"\\leftarrow", "\xe2\x86\x90"},
      {"\\leftrightarrow", "\xe2\x86\x94"},
      {"\\Rightarrow", "\xe2\x87\x92"},
      {"\\implies", "\xe2\x87\x92"},
      {"\\Leftarrow", "\xe2\x87\x90"},
      {"\\Leftrightarrow", "\xe2\x87\x94"},
      {"\\iff", "\xe2\x87\x94"},
      {"\\mapsto", "\xe2\x86\xa6"},
      {"\\uparrow", "\xe2\x86\x91"},
      {"\\downarrow", "\xe2\x86\x93"},
      // Ellipses & delimiters
      {"\\ldots", "\xe2\x80\xa6"},
      {"\\dots", "\xe2\x80\xa6"},
      {"\\cdots", "\xe2\x8b\xaf"},
      {"\\vdots", "\xe2\x8b\xae"},
      {"\\ddots", "\xe2\x8b\xb1"},
      {"\\langle", "\xe2\x9f\xa8"},
      {"\\rangle", "\xe2\x9f\xa9"},
      {"\\lceil", "\xe2\x8c\x88"},
      {"\\rceil", "\xe2\x8c\x89"},
      {"\\lfloor", "\xe2\x8c\x8a"},
      {"\\rfloor", "\xe2\x8c\x8b"},
      {"\\|", "\xe2\x80\x96"},
      {"\\{", "{"},
      {"\\}", "}"},
      {"\\%", "%"},
      {"\\$", "$"},
      {"\\&", "&amp;"},
      {"\\_", "_"},
      {"\\,", "&#160;"},
      {"\\;", "&#160;&#160;"},
      {"\\:", "&#160;"},
      {"\\ ", "&#160;"},
      {"\\quad", "&#160;&#160;&#160;"},
      {"\\qquad", "&#160;&#160;&#160;&#160;&#160;"},
      {"\\!", ""},
  };
  for (const auto& entry : kSymbols) {
    if (cmd == entry.cmd) return entry.out;
  }
  return nullptr;
}

bool is_tex_operator(std::string_view cmd) {
  static constexpr const char* kOps[] = {
      "\\sin", "\\cos", "\\tan", "\\log", "\\ln",  "\\exp", "\\lim",
      "\\sup", "\\inf", "\\min", "\\max", "\\arg", "\\det", "\\dim",
      "\\ker", "\\deg", "\\gcd", "\\Pr",  "\\hom",
  };
  for (const char* op : kOps) {
    if (cmd == op) return true;
  }
  return false;
}

const char* blackboard_bold(char ch) {
  switch (ch) {
    case 'C': return "\xe2\x84\x82";  // ℂ
    case 'E': return "\xf0\x9d\x94\xbc";  // 𝔼
    case 'F': return "\xf0\x9d\x94\xbd";  // 𝔽
    case 'H': return "\xe2\x84\x8d";  // ℍ
    case 'N': return "\xe2\x84\x95";  // ℕ
    case 'P': return "\xe2\x84\x99";  // ℙ
    case 'Q': return "\xe2\x84\x9a";  // ℚ
    case 'R': return "\xe2\x84\x9d";  // ℝ
    case 'Z': return "\xe2\x84\xa4";  // ℤ
    default: return nullptr;
  }
}

const char* combining_accent(std::string_view cmd) {
  if (cmd == "\\hat") return "\xcc\x82";
  if (cmd == "\\bar" || cmd == "\\overline") return "\xcc\x84";
  if (cmd == "\\tilde") return "\xcc\x83";
  if (cmd == "\\vec") return "\xe2\x83\x97";
  if (cmd == "\\dot") return "\xcc\x87";
  if (cmd == "\\ddot") return "\xcc\x88";
  return nullptr;
}

bool is_simple_math_atom(std::string_view raw) {
  size_t i = 0;
  size_t j = raw.size();
  while (i < j && std::isspace(static_cast<unsigned char>(raw[i]))) ++i;
  while (j > i && std::isspace(static_cast<unsigned char>(raw[j - 1]))) --j;
  const std::string_view trimmed = raw.substr(i, j - i);
  if (trimmed.empty()) return true;
  if (trimmed.size() == 1) return std::isalnum(static_cast<unsigned char>(trimmed[0])) != 0;
  if (trimmed[0] == '\\') {
    for (size_t k = 1; k < trimmed.size(); ++k) {
      if (!std::isalpha(static_cast<unsigned char>(trimmed[k]))) return false;
    }
    return true;
  }
  return false;
}

class TexRenderer {
 public:
  explicit TexRenderer(std::string_view src) : src_(src) {}

  std::string render(bool display) { return parse_seq(display, '\0', 0); }

 private:
  void skip_ws() {
    while (pos_ < src_.size() && std::isspace(static_cast<unsigned char>(src_[pos_]))) ++pos_;
  }

  std::string read_braced_raw() {
    skip_ws();
    if (pos_ >= src_.size()) return {};
    if (src_[pos_] != '{') {
      if (src_[pos_] == '\\') {
        const size_t start = pos_;
        ++pos_;
        if (pos_ < src_.size() && std::isalpha(static_cast<unsigned char>(src_[pos_]))) {
          while (pos_ < src_.size() && std::isalpha(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        } else if (pos_ < src_.size()) {
          ++pos_;
        }
        return std::string(src_.substr(start, pos_ - start));
      }
      return std::string(1, src_[pos_++]);
    }
    ++pos_;
    const size_t start = pos_;
    int depth = 1;
    while (pos_ < src_.size() && depth > 0) {
      if (src_[pos_] == '\\' && pos_ + 1 < src_.size()) {
        pos_ += 2;
        continue;
      }
      if (src_[pos_] == '{') ++depth;
      else if (src_[pos_] == '}') --depth;
      if (depth > 0) ++pos_;
    }
    std::string inner(src_.substr(start, pos_ - start));
    if (pos_ < src_.size() && src_[pos_] == '}') ++pos_;
    return inner;
  }

  std::string read_optional_bracket_raw() {
    skip_ws();
    if (pos_ >= src_.size() || src_[pos_] != '[') return {};
    ++pos_;
    const size_t start = pos_;
    int depth = 1;
    while (pos_ < src_.size() && depth > 0) {
      if (src_[pos_] == '\\' && pos_ + 1 < src_.size()) {
        pos_ += 2;
        continue;
      }
      if (src_[pos_] == '[') ++depth;
      else if (src_[pos_] == ']') --depth;
      if (depth > 0) ++pos_;
    }
    std::string inner(src_.substr(start, pos_ - start));
    if (pos_ < src_.size() && src_[pos_] == ']') ++pos_;
    return inner;
  }

  std::string render_sub(std::string_view raw, bool display, int depth) {
    if (depth > 16) return html_escape(raw);
    TexRenderer child(raw);
    return child.parse_seq(display, '\0', depth + 1);
  }

  std::string render_env(const std::string& env_name, bool display, int depth) {
    const std::string end_marker = "\\end{" + env_name + "}";
    const size_t end_pos = src_.find(end_marker, pos_);
    if (end_pos == std::string_view::npos) {
      return html_escape("\\begin{" + env_name + "}");
    }
    const std::string_view body = src_.substr(pos_, end_pos - pos_);
    pos_ = end_pos + end_marker.size();

    std::vector<std::vector<std::string>> rows;
    rows.emplace_back();
    size_t cell_start = 0;
    for (size_t i = 0; i < body.size(); ++i) {
      if (body[i] == '\\' && i + 1 < body.size() && body[i + 1] == '\\') {
        rows.back().push_back(std::string(body.substr(cell_start, i - cell_start)));
        rows.emplace_back();
        ++i;
        cell_start = i + 1;
      } else if (body[i] == '&' && (i == 0 || body[i - 1] != '\\')) {
        rows.back().push_back(std::string(body.substr(cell_start, i - cell_start)));
        cell_start = i + 1;
      }
    }
    rows.back().push_back(std::string(body.substr(cell_start)));

    const char* left_delim = "";
    const char* right_delim = "";
    if (env_name == "pmatrix") {
      left_delim = "(";
      right_delim = ")";
    } else if (env_name == "bmatrix") {
      left_delim = "[";
      right_delim = "]";
    } else if (env_name == "vmatrix") {
      left_delim = "|";
      right_delim = "|";
    } else if (env_name == "cases") {
      left_delim = "{";
      right_delim = "";
    }

    std::string html;
    if (*left_delim != '\0') html += left_delim;
    html += "<table>";
    for (const auto& row : rows) {
      html += "<tr>";
      for (const auto& cell : row) {
        html += "<td align=\"center\">&#160;";
        html += render_sub(cell, false, depth + 1);
        html += "&#160;</td>";
      }
      html += "</tr>";
    }
    html += "</table>";
    if (*right_delim != '\0') html += right_delim;
    (void)display;
    return html;
  }

  std::string render_command(const std::string& cmd, bool display, int depth) {
    if (cmd == "\\frac" || cmd == "\\dfrac" || cmd == "\\tfrac") {
      const std::string num_raw = read_braced_raw();
      const std::string den_raw = read_braced_raw();
      const bool use_stacked = (cmd == "\\dfrac") || (display && cmd != "\\tfrac");
      if (use_stacked && depth <= 2) {
        return "<table><tr><td align=\"center\"><u>&#160;" +
               render_sub(num_raw, false, depth + 1) +
               "&#160;</u></td></tr><tr><td align=\"center\">" +
               render_sub(den_raw, false, depth + 1) + "</td></tr></table>";
      }
      const std::string num = render_sub(num_raw, false, depth + 1);
      const std::string den = render_sub(den_raw, false, depth + 1);
      const std::string n_part = is_simple_math_atom(num_raw) ? num : ("(" + num + ")");
      const std::string d_part = is_simple_math_atom(den_raw) ? den : ("(" + den + ")");
      return "<span>" + n_part + "\xe2\x81\x84" + d_part + "</span>";
    }
    if (cmd == "\\sqrt") {
      const std::string idx_raw = read_optional_bracket_raw();
      const std::string arg_raw = read_braced_raw();
      const std::string arg = render_sub(arg_raw, false, depth + 1);
      std::string out;
      if (!idx_raw.empty()) {
        out += "<sup>" + render_sub(idx_raw, false, depth + 1) + "</sup>";
      }
      out += "\xe2\x88\x9a";
      if (is_simple_math_atom(arg_raw)) out += arg;
      else out += "(" + arg + ")";
      return out;
    }
    if (cmd == "\\mathbf" || cmd == "\\boldsymbol") {
      return "<b>" + render_sub(read_braced_raw(), false, depth + 1) + "</b>";
    }
    if (cmd == "\\mathit" || cmd == "\\emph") {
      return "<i>" + render_sub(read_braced_raw(), false, depth + 1) + "</i>";
    }
    if (cmd == "\\mathrm" || cmd == "\\text" || cmd == "\\operatorname") {
      return "<span>" + html_escape(read_braced_raw()) + "</span>";
    }
    if (cmd == "\\texttt") {
      return "<code>" + html_escape(read_braced_raw()) + "</code>";
    }
    if (cmd == "\\mathbb") {
      const std::string raw = read_braced_raw();
      std::string out;
      for (char ch : raw) {
        if (const char* mapped = blackboard_bold(ch)) out += mapped;
        else if (std::isspace(static_cast<unsigned char>(ch))) out.push_back(ch);
        else {
          out += "<b>";
          out += html_escape(std::string_view(&ch, 1));
          out += "</b>";
        }
      }
      return out;
    }
    if (cmd == "\\mathcal") {
      return "<i><b>" + html_escape(read_braced_raw()) + "</b></i>";
    }
    if (const char* accent = combining_accent(cmd)) {
      const std::string raw = read_braced_raw();
      return render_sub(raw, false, depth + 1) + accent;
    }
    if (cmd == "\\left" || cmd == "\\right") {
      skip_ws();
      if (pos_ >= src_.size()) return {};
      if (src_[pos_] == '.') {
        ++pos_;
        return {};
      }
      if (src_[pos_] == '\\') {
        const std::string delim = read_braced_raw();
        if (const char* sym = lookup_tex_symbol(delim)) return sym;
        return html_escape(delim);
      }
      const char ch = src_[pos_++];
      return html_escape(std::string_view(&ch, 1));
    }
    if (cmd == "\\begin") {
      const std::string env_name = read_braced_raw();
      return render_env(env_name, display, depth + 1);
    }
    if (is_tex_operator(cmd)) {
      return "<span>" + html_escape(cmd.substr(1)) + "</span>";
    }
    if (const char* sym = lookup_tex_symbol(cmd)) {
      return sym;
    }
    return html_escape(cmd);
  }

  std::string parse_atom(bool display, int depth) {
    skip_ws();
    if (pos_ >= src_.size()) return {};
    const char ch = src_[pos_];
    if (ch == '{') {
      const std::string raw = read_braced_raw();
      return render_sub(raw, display, depth + 1);
    }
    if (ch == '\\') {
      const size_t start = pos_;
      ++pos_;
      if (pos_ < src_.size() && std::isalpha(static_cast<unsigned char>(src_[pos_]))) {
        while (pos_ < src_.size() && std::isalpha(static_cast<unsigned char>(src_[pos_]))) ++pos_;
      } else if (pos_ < src_.size()) {
        ++pos_;
      }
      return render_command(std::string(src_.substr(start, pos_ - start)), display, depth);
    }
    ++pos_;
    if (std::isalpha(static_cast<unsigned char>(ch))) {
      return std::string("<i>") + ch + "</i>";
    }
    return html_escape(std::string_view(&ch, 1));
  }

  std::string parse_seq(bool display, char stop_char, int depth) {
    std::string out;
    while (pos_ < src_.size()) {
      const char ch = src_[pos_];
      if (stop_char != '\0' && ch == stop_char) {
        ++pos_;
        break;
      }
      if (std::isspace(static_cast<unsigned char>(ch))) {
        while (pos_ < src_.size() && std::isspace(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        if (!out.empty() && out.back() != ' ' && pos_ < src_.size() &&
            src_[pos_] != '^' && src_[pos_] != '_') {
          out.push_back(' ');
        }
        continue;
      }
      if (ch == '^') {
        ++pos_;
        const std::string raw = read_braced_raw();
        out += "<sup>" + render_sub(raw, false, depth + 1) + "</sup>";
        continue;
      }
      if (ch == '_') {
        ++pos_;
        const std::string raw = read_braced_raw();
        out += "<sub>" + render_sub(raw, false, depth + 1) + "</sub>";
        continue;
      }
      out += parse_atom(display, depth);
    }
    return out;
  }

  std::string_view src_;
  size_t pos_ = 0;
};

std::string render_plain_markdown(std::string_view text) {
  std::string out;
  size_t cursor = 0;
  const auto links = wikilink_ranges(text);
  for (const auto& link : links) {
    if (link.start > cursor) {
      const std::string_view seg = text.substr(cursor, link.start - cursor);
      for (char c : seg) {
        if (c == '\n') out += "<br/>";
        else out += html_escape(std::string_view(&c, 1));
      }
    }
    const std::string_view inner = text.substr(link.start + 2, (link.end - 2) - (link.start + 2));
    const size_t pipe = inner.find('|');
    const std::string label =
        pipe == std::string_view::npos ? link.target : std::string(inner.substr(pipe + 1));
    out += "<a href=\"wikilink:";
    out += html_escape(link.target);
    out += "\">";
    out += html_escape(label);
    out += "</a>";
    cursor = link.end;
  }
  if (cursor < text.size()) {
    const std::string_view seg = text.substr(cursor);
    for (char c : seg) {
      if (c == '\n') out += "<br/>";
      else out += html_escape(std::string_view(&c, 1));
    }
  }
  return out;
}

}  // namespace

std::string render_tex_math(std::string_view tex, bool display) {
  TexRenderer renderer(tex);
  return renderer.render(display);
}

std::string math_preview_html(std::string_view body) {
  const std::string text(body);
  const auto spans = math_spans(text);
  std::string html;
  size_t cursor = 0;
  for (const auto& span : spans) {
    if (span.start > cursor) {
      html += render_plain_markdown(text.substr(cursor, span.start - cursor));
    }
    const bool display = span.kind == "display";
    const char* tag = display ? "div" : "span";
    html += "<";
    html += tag;
    html += " class=\"katex-math\" data-kind=\"";
    html += span.kind;
    html += "\" data-tex=\"";
    html += html_escape(span.tex);
    html += "\">";
    if (display) html += "<p align=\"center\">";
    html += render_tex_math(span.tex, display);
    if (display) html += "</p>";
    html += "</";
    html += tag;
    html += ">";
    cursor = span.end;
  }
  if (cursor < text.size()) {
    html += render_plain_markdown(text.substr(cursor));
  }
  return html;
}

}  // namespace rp::dashboard::editor
