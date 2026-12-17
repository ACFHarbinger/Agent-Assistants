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

std::string math_preview_html(std::string_view body) {
  const std::string text(body);
  const auto spans = math_spans(text);
  std::string html;
  size_t cursor = 0;
  auto esc = [](std::string_view raw) {
    std::string out;
    for (char c : raw) {
      if (c == '&') out += "&amp;";
      else if (c == '<') out += "&lt;";
      else if (c == '>') out += "&gt;";
      else out.push_back(c);
    }
    return out;
  };
  for (const auto& span : spans) {
    if (span.start > cursor) html += esc(text.substr(cursor, span.start - cursor));
    const char* tag = span.kind == "display" ? "div" : "span";
    html += "<";
    html += tag;
    html += " class=\"katex-math\" data-kind=\"";
    html += span.kind;
    html += "\">";
    html += esc(span.tex);
    html += "</";
    html += tag;
    html += ">";
    cursor = span.end;
  }
  if (cursor < text.size()) html += esc(text.substr(cursor));
  return html;
}

}  // namespace rp::dashboard::editor
