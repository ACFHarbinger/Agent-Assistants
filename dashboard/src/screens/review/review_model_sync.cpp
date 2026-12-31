// Qt-free C++17 core for the native dashboard Review screen (#219). See review_model.hpp.
#include "review_model.hpp"

#include <algorithm>
#include <cctype>
#include <regex>

#include "review_model_detail.hpp"

namespace rp::dashboard::review {

std::string verdict_request_json(Library root, const std::string& rel, const std::string& verdict,
                                 const std::string& note, bool watched_all,
                                 const std::optional<std::string>& worktree, const std::optional<int>& score,
                                 std::optional<bool> wrong_for_character, const std::string& sha256,
                                 const std::string& revision, const std::string& op_id, bool cleared,
                                 const std::string& expect_op_id, const std::string& undo_of) {
  JsonValue body = JsonValue::make_object();
  body.object["root"] = JsonValue::make_string(library_id(root));
  body.object["path"] = JsonValue::make_string(rel);
  body.object["verdict"] = JsonValue::make_string(verdict);
  body.object["note"] = JsonValue::make_string(note);
  body.object["watched_all"] = JsonValue::make_bool(watched_all);
  body.object["worktree"] = json_opt_string(worktree);
  if (score.has_value()) body.object["score"] = JsonValue::make_number(*score);
  if (wrong_for_character.has_value())
    body.object["wrong_for_character"] = JsonValue::make_bool(*wrong_for_character);
  if (!sha256.empty()) body.object["sha256"] = JsonValue::make_string(sha256);
  if (!revision.empty()) body.object["revision"] = JsonValue::make_string(revision);
  if (!op_id.empty()) body.object["op_id"] = JsonValue::make_string(op_id);
  if (cleared) body.object["cleared"] = JsonValue::make_bool(true);
  if (!expect_op_id.empty()) body.object["expect_op_id"] = JsonValue::make_string(expect_op_id);
  if (!undo_of.empty()) body.object["undo_of"] = JsonValue::make_string(undo_of);
  return json_stringify(body);
}

ReviewNav parse_review_nav(const std::string& hash) {
  ReviewNav out;
  std::string text = hash;
  if (!text.empty() && text[0] == '#') text = text.substr(1);
  if (!text.empty() && text[0] == '/') text = text.substr(1);
  const size_t q = text.find('?');
  std::string path = q == std::string::npos ? text : text.substr(0, q);
  const std::string query = q == std::string::npos ? "" : text.substr(q + 1);
  const size_t slash = path.find('/');
  out.route = slash == std::string::npos ? path : path.substr(0, slash);

  std::map<std::string, std::vector<std::string>> params;
  size_t begin = 0;
  while (begin <= query.size()) {
    size_t amp = query.find('&', begin);
    std::string pair = amp == std::string::npos ? query.substr(begin) : query.substr(begin, amp - begin);
    if (!pair.empty()) {
      const size_t eq = pair.find('=');
      std::string key = eq == std::string::npos ? pair : pair.substr(0, eq);
      std::string value = eq == std::string::npos ? "" : pair.substr(eq + 1);
      // URLSearchParams-style: '+' means space, then percent-decode.
      std::string decoded;
      for (size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '+') {
          decoded += ' ';
        } else if (value[i] == '%' && i + 2 < value.size() && std::isxdigit(value[i + 1]) &&
                   std::isxdigit(value[i + 2])) {
          auto hex = [](char c) -> unsigned {
            if (c >= '0' && c <= '9') return static_cast<unsigned>(c - '0');
            if (c >= 'a' && c <= 'f') return static_cast<unsigned>(c - 'a' + 10);
            return static_cast<unsigned>(c - 'A' + 10);
          };
          decoded += static_cast<char>((hex(value[i + 1]) << 4) | hex(value[i + 2]));
          i += 2;
        } else {
          decoded += value[i];
        }
      }
      params[std::move(key)].push_back(std::move(decoded));
    }
    if (amp == std::string::npos) break;
    begin = amp + 1;
  }

  auto collect = [&params](const std::vector<const char*>& keys) {
    std::vector<std::string> values;
    for (const char* key : keys) {
      auto it = params.find(key);
      if (it == params.end()) continue;
      for (const std::string& raw : it->second) {
        size_t start = 0;
        while (start <= raw.size()) {
          size_t comma = raw.find(',', start);
          std::string item = comma == std::string::npos ? raw.substr(start) : raw.substr(start, comma - start);
          size_t first = item.find_first_not_of(" \t");
          size_t last = item.find_last_not_of(" \t");
          item = first == std::string::npos ? "" : item.substr(first, last - first + 1);
          if (!item.empty()) values.push_back(item);
          if (comma == std::string::npos) break;
          start = comma + 1;
        }
      }
    }
    return values;
  };

  out.paths = collect({"paths", "path"});
  out.worktrees = collect({"worktree", "worktrees"});

  auto lib = params.find("library");
  if (lib != params.end() && !lib->second.empty()) {
    if (auto parsed = parse_library(lib->second.back())) out.library = *parsed;
  }
  auto type = params.find("type");
  if (type != params.end() && !type->second.empty()) {
    if (auto parsed = parse_type_filter(type->second.back())) out.type = *parsed;
  }
  auto dir = params.find("dir");
  if (dir != params.end() && !dir->second.empty()) out.dir = sanitize_dir(dir->second.back());
  auto unreviewed = params.find("unreviewed");
  if (unreviewed != params.end() && !unreviewed->second.empty()) {
    const std::string value = lower(unreviewed->second.back());
    out.unreviewed_only = value == "1" || value == "true" || value == "yes";
  }
  out.has_any_param = !params.empty();
  return out;
}

std::optional<ReviewAction> review_action_for_key(const std::string& key_text, bool item_open) {
  if (key_text == "Left") {
    if (item_open) return ReviewAction::Prev;
    return std::nullopt;
  }
  if (key_text == "Right") {
    if (item_open) return ReviewAction::Next;
    return std::nullopt;
  }
  if (key_text == "Escape") return ReviewAction::Close;
  if (key_text == "f" || key_text == "F") return ReviewAction::ToggleZoom;
  if (key_text == "+" || key_text == "=") return ReviewAction::ZoomIn;
  if (key_text == "-" || key_text == "_") return ReviewAction::ZoomOut;
  if (key_text == "0") return ReviewAction::ZoomFit;
  if (item_open) {
    if (key_text == "k" || key_text == "K") return ReviewAction::Keep;
    if (key_text == "m" || key_text == "M") return ReviewAction::Maybe;
    if (key_text == "r" || key_text == "R") return ReviewAction::Reject;
  }
  return std::nullopt;
}

int review_selection_index(const std::vector<GridItem>& items, const std::string& key) {
  if (key.empty()) return 0;
  for (std::size_t i = 0; i < items.size(); ++i) {
    if (item_key(items[i]) == key) return static_cast<int>(i) + 1;
  }
  return 0;
}

std::string format_review_position(int index_1based, int total) {
  if (total < 0) total = 0;
  if (index_1based < 0) index_1based = 0;
  if (index_1based > total) index_1based = total;
  return std::to_string(index_1based) + " of " + std::to_string(total);
}

std::string review_keyboard_hint() {
  // Keys match review_action_for_key (Left/Right, Esc, F, +/=, -/_, 0, K/M/R)
  // plus F5 reload, which the widget handles and is not a verdict.
  return "Left/Right previous/next · K keep · M maybe · R reject · F zoom · +/- zoom · 0 fit · "
         "Esc close · F5 reload";
}

std::string size_text(long long bytes) {
  if (bytes >= 1000000) {
    const double mb = static_cast<double>(bytes) / 1000000.0;
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f MB", mb);
    return buf;
  }
  return std::to_string(std::max<long long>(1, (bytes + 500) / 1000)) + " kB";
}

std::optional<std::string> extract_seed(const std::string& name) {
  static const std::regex kSeed(R"(seed[_-]?([0-9]+))", std::regex_constants::icase);
  std::smatch match;
  if (std::regex_search(name, match, kSeed)) return match[1].str();
  return std::nullopt;
}

int clamp_thumb(int px) {
  if (px < kThumbMin) return kThumbMin;
  if (px > kThumbMax) return kThumbMax;
  return px;
}

std::string thumbnail_caption(const GridItem& item, const VerdictIndex& verdicts) {
  std::string caption = item.worktree.has_value() ? item.name + " · " + *item.worktree : item.name;
  if (!is_pack_root(item.library) && item.size.has_value()) {
    caption += "\n" + kind_string(item.kind) + " · " + size_text(*item.size);
    if (item.has_record) caption += " · take record";
  }
  if (!is_pack_root(item.library)) {
    if (const Verdict* verdict = find_verdict(verdicts, item_rel(item, ""), item.worktree)) {
      caption += "\n" + verdict->verdict;
      if (verdict->watched_all) caption += " · watched";
    }
  }
  return caption;
}

// ---------------------------------------------------------------------------
// Thumbnail pipeline helpers (#240)

std::string fnv1a64_hex(const std::string& raw) {
  unsigned long long hash = 14695981039346656037ULL;  // FNV offset basis
  for (unsigned char c : raw) {
    hash ^= c;
    hash *= 1099511628211ULL;  // FNV prime
  }
  char buf[17];
  std::snprintf(buf, sizeof(buf), "%016llx", hash);
  return buf;
}

std::string thumb_cache_key(const std::string& root, const std::string& rel, long long mtime, int px) {
  return root + "|" + rel + "|" + std::to_string(mtime) + "|" + std::to_string(px);
}

std::string thumb_cache_filename(const std::string& key) { return fnv1a64_hex(key) + ".png"; }

std::map<std::string, std::string> resolve_media_roots(const std::string& repo_root,
                                                       const std::map<std::string, std::string>& env) {
  const std::string home = [&] {
    const auto it = env.find("HOME");
    return it == env.end() ? std::string() : it->second;
  }();
  auto repo = [&](std::initializer_list<const char*> parts) {
    std::string path = repo_root;
    for (const char* part : parts) {
      if (!path.empty() && path.back() != '/') path += '/';
      path += part;
    }
    return path;
  };
  std::map<std::string, std::string> out;
  const auto env_or = [&](const char* key, const std::string& fallback) {
    const auto it = env.find(key);
    return (it == env.end() || it->second.empty()) ? fallback : it->second;
  };
  out["clips"] = env_or("ROGUE_PLAY_MEDIA_CLIPS", repo({"temp", "renders", "clips"}));
  out["concepts"] = env_or("ROGUE_PLAY_MEDIA_CONCEPTS", repo({"game", "art", "concepts"}));
  out["ui"] = env_or("ROGUE_PLAY_MEDIA_UI", repo({"game", "art", "ui"}));
  out["models"] = env_or("ROGUE_PLAY_MEDIA_MODELS", repo({"temp", "renders", "models"}));
  out["art_models"] = env_or("ROGUE_PLAY_MEDIA_ART_MODELS", repo({"game", "art", "models"}));
  out["packs"] = env_or("ROGUE_PLAY_PACKS", repo({"game", "build", "art_samples"}));
  std::string outfits;
  if (!home.empty()) outfits = home + "/.rp-staging/outfit-mining/fullpass";
  out["outfits"] = env_or("ROGUE_PLAY_MEDIA_OUTFITS", outfits);
  out["igp"] = env_or("ROGUE_PLAY_MEDIA_IGP", "/run/media/pkhunter/3d451180-2fa3-4340-a650-d16d05c4b491/IGP");
  return out;
}

ItemMetaText index_meta_text_lines(const std::vector<std::string>& lines) {
  // Newest row per (root, worktree, path) wins; std::map key order is fine for
  // a lookup index.
  std::map<std::string, JsonValue> latest;
  for (const std::string& line : lines) {
    JsonValue row;
    if (!json_parse(line, row) || !row.is_object()) continue;
    const JsonValue& overrides = row.at("overrides");
    if (!overrides.is_object()) continue;
    const JsonValue& path = row.at("path");
    if (!path.is_string() || path.as_string().empty()) continue;
    const JsonValue& worktree = row.at("worktree");
    const std::optional<std::string> tree =
        worktree.is_string() && !worktree.as_string().empty()
            ? std::optional(worktree.as_string())
            : std::nullopt;
    // The grid filters within one library, so rel keys are unique there.
    latest[badge_key(path.as_string(), tree)] = overrides;
  }
  ItemMetaText out;
  for (const auto& [key, overrides] : latest) {
    std::vector<std::string> tokens;
    const JsonValue& tags = overrides.at("tags");
    if (tags.is_array()) {
      for (const JsonValue& tag : tags.array) {
        if (tag.is_string()) tokens.push_back(tag.as_string());
      }
    }
    for (const char* field : {"characters", "concepts", "labels"}) {
      const JsonValue& value = overrides.at(field);
      if (value.is_array()) {
        for (const JsonValue& entry : value.array) {
          if (entry.is_string()) tokens.push_back(entry.as_string());
        }
      }
    }
    for (const char* field : {"series", "note", "tier"}) {
      const JsonValue& value = overrides.at(field);
      if (value.is_string() && !value.as_string().empty()) tokens.push_back(value.as_string());
    }
    if (!tokens.empty()) out[key] = std::move(tokens);
  }
  return out;
}

// ---------------------------------------------------------------------------
// JSON -> structs

namespace {

bool parse_media_listing(const JsonValue& v, MediaListing& out) {
  if (!v.is_object()) return false;
  out.root = v.at("root").as_string();
  out.path = v.at("path").as_string();
  const JsonValue& dirs = v.at("dirs");
  if (dirs.is_array())
    for (const JsonValue& d : dirs.array) out.dirs.push_back(d.as_string());
  const JsonValue& files = v.at("files");
  if (files.is_array()) {
    for (const JsonValue& f : files.array) {
      MediaFile file;
      file.name = f.at("name").as_string();
      file.kind = kind_from_server(f.at("kind").as_string());
      file.size = f.at("size").as_int();
      file.mtime = f.at("mtime").as_int();
      file.revision = f.at("revision").as_string();
      file.has_record = f.at("has_record").as_bool();
      file.worktree = optional_string(f.at("worktree"));
      file.reviewed = f.at("reviewed").as_bool();
      file.seen = f.at("seen").as_bool();
      out.files.push_back(std::move(file));
    }
  }
  out.truncated = v.at("truncated").as_bool();
  return true;
}

}  // namespace

std::optional<MediaListing> media_listing_from_json(const std::string& body, std::string* error) {
  JsonValue v;
  if (!json_parse(body, v) || !v.is_object()) {
    if (error) *error = "media listing is not a JSON object";
    return std::nullopt;
  }
  MediaListing out;
  if (!parse_media_listing(v, out)) {
    if (error) *error = "media listing is missing required fields";
    return std::nullopt;
  }
  return out;
}

std::optional<PackListing> pack_listing_from_json(const std::string& body, std::string* error) {
  JsonValue v;
  if (!json_parse(body, v) || !v.is_object()) {
    if (error) *error = "pack listing is not a JSON object";
    return std::nullopt;
  }
  PackListing out;
  out.path = v.at("path").as_string();
  const JsonValue& dirs = v.at("dirs");
  if (dirs.is_array())
    for (const JsonValue& d : dirs.array) out.dirs.push_back(d.as_string());
  const JsonValue& images = v.at("images");
  if (images.is_array()) {
    for (const JsonValue& img : images.array) {
      PackImage image;
      if (img.is_string()) {
        image.name = img.as_string();
      } else {
        image.name = img.at("name").as_string();
        image.worktree = optional_string(img.at("worktree"));
      }
      out.images.push_back(std::move(image));
    }
  }
  out.truncated = v.at("truncated").as_bool();
  return out;
}

std::vector<std::pair<std::string, bool>> roots_from_json(const std::string& body) {
  std::vector<std::pair<std::string, bool>> out;
  JsonValue v;
  if (!json_parse(body, v)) return out;
  const JsonValue& roots = v.at("roots");
  if (!roots.is_array()) return out;
  for (const JsonValue& row : roots.array) {
    out.emplace_back(row.at("id").as_string(), row.at("present").as_bool());
  }
  return out;
}

UnreviewedCount unreviewed_from_json(const std::string& body) {
  UnreviewedCount out;
  JsonValue v;
  if (!json_parse(body, v)) return out;
  out.total = v.at("total").as_int();
  const JsonValue& by_root = v.at("by_root");
  if (by_root.is_object()) {
    for (const auto& [root, count] : by_root.object) out.by_root[root] = count.as_int();
  }
  return out;
}

MarkDirResult mark_dir_result_from_json(const std::string& body) {
  MarkDirResult out;
  JsonValue v;
  if (!json_parse(body, v)) return out;
  out.root = v.at("root").as_string();
  out.dir = v.at("dir").as_string();
  out.folders = v.at("folders").as_int();
  out.files = v.at("files").as_int();
  out.marked = v.at("marked").as_int();
  return out;
}

bool media_info_from_json(const std::string& body, long long& size, JsonValue& record) {
  JsonValue v;
  if (!json_parse(body, v) || !v.is_object()) return false;
  size = v.at("size").as_int();
  record = v.at("record");
  return true;
}

// ---------------------------------------------------------------------------
// Blind compare (ClipPlayer sync group)

const std::vector<double>& clip_speeds() {
  static const std::vector<double> speeds = {0.1, 0.25, 0.5, 1.0, 2.0};
  return speeds;
}

double frame_rate_from_record(const JsonValue& record) {
  const double fps = record.is_object() ? record.at("fps").as_number() : 0.0;
  return fps > 0.0 && fps <= 120.0 ? fps : 16.0;
}

double next_shared_time(double current_s, int delta_frames, double fps, double duration_s) {
  const double span = duration_s > 0.0 ? duration_s : 0.0;
  const double step = fps > 0.0 ? static_cast<double>(delta_frames) / fps : 0.0;
  const double next = current_s + step;
  if (next < 0.0) return 0.0;
  if (next > span) return span;
  return next;
}

std::vector<GridItem> compare_candidates(const std::vector<GridItem>& items, const std::string& open_key) {
  std::vector<GridItem> out;
  for (const GridItem& item : items) {
    if (item.kind == Kind::Video && item_key(item) != open_key) out.push_back(item);
  }
  return out;
}

std::optional<GridItem> compare_target(const std::vector<GridItem>& items, const std::string& key) {
  if (key.empty()) return std::nullopt;
  for (const GridItem& item : items) {
    if (item.kind == Kind::Video && item_key(item) == key) return item;
  }
  return std::nullopt;
}

void SyncedClipGroup::clear() { players_.clear(); }

std::size_t SyncedClipGroup::add_player(double duration_s) {
  players_.push_back(Player{0.0, duration_s});
  return players_.size() - 1;
}

void SyncedClipGroup::set_time(std::size_t index, double time_s) {
  if (index < players_.size()) players_[index].time_s = time_s;
}

void SyncedClipGroup::set_duration(std::size_t index, double duration_s) {
  if (index < players_.size()) players_[index].duration_s = duration_s;
}

double SyncedClipGroup::time_at(std::size_t index) const {
  return index < players_.size() ? players_[index].time_s : 0.0;
}

}  // namespace rp::dashboard::review
