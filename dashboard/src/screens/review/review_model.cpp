// Qt-free C++17 core for the native dashboard Review screen (#219). See review_model.hpp.
#include "review_model.hpp"

#include <algorithm>
#include <cctype>
#include <regex>

#include "review_model_detail.hpp"

namespace rp::dashboard::review {

const std::vector<Library>& all_libraries() {
  static const std::vector<Library> kOrder = {Library::Packs,  Library::Concepts, Library::Ui,
                                              Library::Clips,  Library::Models,   Library::ArtModels,
                                              Library::Outfits, Library::Igp};
  return kOrder;
}

std::string library_id(Library lib) {
  switch (lib) {
    case Library::Packs: return "packs";
    case Library::Concepts: return "concepts";
    case Library::Ui: return "ui";
    case Library::Clips: return "clips";
    case Library::Models: return "models";
    case Library::ArtModels: return "art_models";
    case Library::Outfits: return "outfits";
    case Library::Igp: return "igp";
  }
  return "";
}

std::optional<Library> parse_library(const std::string& id) {
  for (Library lib : all_libraries()) {
    if (library_id(lib) == id) return lib;
  }
  return std::nullopt;
}

std::string library_label(Library lib) {
  switch (lib) {
    case Library::Packs: return "Packs (game/build/art_samples)";
    case Library::Concepts: return "Stills (game/art/concepts)";
    case Library::Ui: return "UI assets (game/art/ui)";
    case Library::Clips: return "Clips (temp/renders/clips)";
    case Library::Models: return "3D models (temp/renders/models)";
    case Library::ArtModels: return "3D art models (game/art/models)";
    case Library::Outfits: return "Outfit batches (outfit-mining, outside the repo)";
    case Library::Igp: return "IGP benchmark candidates (dataset volume)";
  }
  return "";
}

std::optional<VerdictFilter> parse_verdict_filter(const std::string& id) {
  for (VerdictFilter filter : {VerdictFilter::All, VerdictFilter::Keep, VerdictFilter::Maybe,
                               VerdictFilter::Reject, VerdictFilter::Unrated}) {
    if (verdict_filter_id(filter) == id) return filter;
  }
  return std::nullopt;
}

std::string verdict_filter_id(VerdictFilter filter) {
  switch (filter) {
    case VerdictFilter::All: return "all";
    case VerdictFilter::Keep: return "keep";
    case VerdictFilter::Maybe: return "maybe";
    case VerdictFilter::Reject: return "reject";
    case VerdictFilter::Unrated: return "unrated";
  }
  return "all";
}

std::string verdict_filter_label(VerdictFilter filter) {
  switch (filter) {
    case VerdictFilter::All: return "All verdicts";
    case VerdictFilter::Keep: return "Keep";
    case VerdictFilter::Maybe: return "Maybe";
    case VerdictFilter::Reject: return "Reject";
    case VerdictFilter::Unrated: return "Unrated";
  }
  return "All verdicts";
}

bool is_shared_root(Library lib) { return lib == Library::Outfits || lib == Library::Igp; }
bool is_pack_root(Library lib) { return lib == Library::Packs; }

Kind kind_from_name(const std::string& name) {
  const size_t dot = name.find_last_of('.');
  const std::string ext = dot == std::string::npos ? "" : lower(name.substr(dot));
  if (ext == ".ogv" || ext == ".mp4" || ext == ".webm") return Kind::Video;
  if (ext == ".glb" || ext == ".gltf" || ext == ".obj" || ext == ".fbx" ||
      ext == ".vrm" || ext == ".blend" || ext == ".dae" || ext == ".stl" ||
      ext == ".ply")
    return Kind::Model;
  return Kind::Image;
}

std::string kind_string(Kind kind) {
  switch (kind) {
    case Kind::Video: return "video";
    case Kind::Image: return "image";
    case Kind::Model: return "model";
  }
  return "image";
}

std::optional<TypeFilter> parse_type_filter(const std::string& id) {
  if (id == "all") return TypeFilter::All;
  if (id == "image") return TypeFilter::Image;
  if (id == "video") return TypeFilter::Video;
  if (id == "model") return TypeFilter::Model;
  return std::nullopt;
}

std::string type_filter_label(TypeFilter filter) {
  switch (filter) {
    case TypeFilter::All: return "All";
    case TypeFilter::Image: return "Images";
    case TypeFilter::Video: return "Clips";
    case TypeFilter::Model: return "Models";
  }
  return "All";
}

Library default_library_for_type(TypeFilter kind, Library current) {
  if (kind == TypeFilter::Video) return Library::Clips;
  if (kind == TypeFilter::Model) return current == Library::ArtModels ? Library::ArtModels : Library::Models;
  if (kind == TypeFilter::Image &&
      (current == Library::Clips || current == Library::Models || current == Library::ArtModels))
    return Library::Packs;
  return current;
}

MediaListing merge_listings(const std::vector<MediaListing>& listings) {
  MediaListing out;
  std::vector<std::string> seen_dirs;
  for (const MediaListing& one : listings) {
    if (out.root.empty()) out.root = one.root;
    if (out.path.empty()) out.path = one.path;
    for (const std::string& dir : one.dirs) {
      if (std::find(seen_dirs.begin(), seen_dirs.end(), dir) == seen_dirs.end()) {
        seen_dirs.push_back(dir);
        out.dirs.push_back(dir);
      }
    }
    out.files.insert(out.files.end(), one.files.begin(), one.files.end());
    out.truncated = out.truncated || one.truncated;
  }
  return out;
}

std::string verdict_key(const std::string& path, const std::optional<std::string>& worktree) {
  return worktree.has_value() ? *worktree + "::" + path : path;
}

VerdictIndex index_verdicts(const JsonValue& payload) {
  VerdictIndex out;
  const JsonValue& raw = payload.at("verdicts");
  const JsonValue& rows = raw.is_null() ? payload : raw;
  if (rows.is_array()) {
    for (const JsonValue& row : rows.array) {
      const std::string path = row.at("path").as_string();
      if (path.empty()) continue;
      if (row.at("cleared").as_bool()) continue;
      const std::optional<std::string> tree = optional_string(row.at("worktree"));
      Verdict verdict = verdict_from_json(row);
      out[verdict_key(path, tree)] = verdict;
      if (!tree.has_value() && out.count(path) == 0) out[path] = verdict;
    }
    return out;
  }
  if (rows.is_object()) {
    for (const auto& [path, value] : rows.object) out[path] = verdict_from_json(value);
  }
  return out;
}

std::string badge_key(const std::string& rel, const std::optional<std::string>& worktree) {
  return worktree.has_value() ? *worktree + "::" + rel : rel;
}

std::map<std::string, MetaBadge> index_meta_badges(const JsonValue& payload) {
  std::map<std::string, MetaBadge> out;
  const JsonValue& files = payload.at("files");
  if (!files.is_array()) return out;
  for (const JsonValue& row : files.array) {
    MetaBadge badge;
    badge.name = row.at("name").as_string();
    badge.path = row.at("path").as_string();
    badge.worktree = optional_string(row.at("worktree"));
    badge.tier = row.at("tier").as_string();
    badge.tier_source = row.at("tier_source").as_string();
    badge.school_flag = row.at("school_flag").as_bool();
    const JsonValue& warnings = row.at("warnings");
    if (warnings.is_array())
      for (const JsonValue& w : warnings.array) badge.warnings.push_back(w.as_string());
    const JsonValue& manual = row.at("manual_fields");
    if (manual.is_array())
      for (const JsonValue& m : manual.array) badge.manual_fields.push_back(m.as_string());
    if (!badge.path.empty()) out[badge_key(badge.path, badge.worktree)] = badge;
  }
  return out;
}

std::string item_key(const GridItem& item) {
  const std::string rel = item_rel(item, "");
  const std::string lib = library_id(item.library);
  return item.worktree.has_value() ? lib + "::" + *item.worktree + "::" + rel : lib + "::" + rel;
}

std::string item_rel(const GridItem& item, const std::string& dir) {
  if (!item.rel.empty()) return item.rel;
  return dir.empty() ? item.name : dir + "/" + item.name;
}

std::string model_character(const GridItem& item) {
  static const std::string kFolder = "characters/";
  const std::string rel = item_rel(item, "");
  if (item.library != Library::ArtModels || item.kind != Kind::Model || rel.rfind(kFolder, 0) != 0)
    return "";
  const size_t end = rel.find('/', kFolder.size());
  if (end == std::string::npos || rel.find('/', end + 1) == std::string::npos) return "";
  return rel.substr(kFolder.size(), end - kFolder.size());
}

const Verdict* find_verdict(const VerdictIndex& verdicts, const std::string& rel,
                            const std::optional<std::string>& worktree) {
  auto it = verdicts.end();
  if (worktree.has_value()) it = verdicts.find(verdict_key(rel, worktree));
  if (it == verdicts.end()) it = verdicts.find(rel);
  return it == verdicts.end() ? nullptr : &it->second;
}

bool is_reviewed(const GridItem& item, const VerdictIndex& verdicts) {
  if (is_pack_root(item.library)) return true;
  if (item.reviewed) return true;
  return verdict_of(item, verdicts) != nullptr;
}

const Verdict* verdict_of(const GridItem& item, const VerdictIndex& verdicts) {
  const auto* prior = find_verdict(verdicts, item_rel(item, ""), item.worktree);
  if (prior && !prior->revision.empty() && !item.revision.empty() && prior->revision != item.revision)
    return nullptr;
  return prior;
}

std::string seen_key_of(const GridItem& item) {
  const std::string rel = item_rel(item, "");
  const std::string lib = library_id(item.library);
  return item.worktree.has_value() ? lib + "::" + *item.worktree + "::" + rel : lib + "::" + rel;
}

bool is_seen(const GridItem& item) { return item.seen; }

bool is_new_item(const GridItem& item, const VerdictIndex& verdicts) {
  return !is_pack_root(item.library) && !is_reviewed(item, verdicts) && !is_seen(item);
}

LinkedPath parse_linked_path(std::string raw, Library fallback) {
  LinkedPath out;
  out.library = fallback == Library::Packs ? Library::Concepts : fallback;
  size_t start = raw.find_first_not_of('/');
  std::string rel = start == std::string::npos ? "" : raw.substr(start);
  for (Library root : {Library::Concepts, Library::Ui, Library::Clips, Library::Models, Library::ArtModels,
                       Library::Outfits, Library::Igp}) {
    const std::string id = library_id(root);
    if (rel == id || rel.rfind(id + "/", 0) == 0) {
      out.library = root;
      rel = rel.substr(id.size());
      size_t sub = rel.find_first_not_of('/');
      rel = sub == std::string::npos ? "" : rel.substr(sub);
      break;
    }
  }
  std::vector<std::string> parts;
  size_t begin = 0;
  while (begin <= rel.size()) {
    size_t slash = rel.find('/', begin);
    std::string part = slash == std::string::npos ? rel.substr(begin) : rel.substr(begin, slash - begin);
    if (!part.empty()) parts.push_back(part);
    if (slash == std::string::npos) break;
    begin = slash + 1;
  }
  out.rel.clear();
  for (size_t i = 0; i < parts.size(); ++i) {
    if (i) out.rel += "/";
    out.rel += parts[i];
  }
  out.name = parts.empty() ? rel : parts.back();
  std::string dir;
  for (size_t i = 0; i + 1 < parts.size(); ++i) {
    if (i) dir += "/";
    dir += parts[i];
  }
  out.dir = dir;
  return out;
}

bool is_linked_item(const GridItem& item, const std::vector<LinkedPath>& linked) {
  if (linked.empty()) return false;
  const std::string rel = item_rel(item, "");
  for (const LinkedPath& row : linked) {
    if (row.rel == rel || row.name == item.name) return true;
  }
  return false;
}

std::vector<GridItem> filter_items(const std::vector<GridItem>& items, const ItemFilter& filter,
                                   const VerdictIndex& verdicts, const ItemMetaText& meta_text) {
  const std::string query = lower(filter.query);
  const std::optional<Kind> wanted = filter.type == TypeFilter::All
                                         ? std::nullopt
                                         : std::optional(kind_for_type_filter(filter.type));
  std::vector<GridItem> out;
  for (const GridItem& item : items) {
    if (wanted.has_value() && item.kind != *wanted) continue;
    if (!query.empty() && lower(item.name).find(query) == std::string::npos) continue;
    if (filter.unreviewed_only && (is_pack_root(item.library) || is_reviewed(item, verdicts) || is_seen(item)))
      continue;
    if (!filter.linked.empty() && !is_linked_item(item, filter.linked)) continue;
    if (filter.verdict != VerdictFilter::All) {
      const Verdict* verdict = verdict_of(item, verdicts);
      const std::string value = verdict == nullptr ? "" : verdict->verdict;
      switch (filter.verdict) {
        case VerdictFilter::All: break;
        case VerdictFilter::Unrated: if (!value.empty()) continue; break;
        case VerdictFilter::Keep: if (value != "keep") continue; break;
        case VerdictFilter::Maybe: if (value != "maybe") continue; break;
        case VerdictFilter::Reject: if (value != "reject") continue; break;
      }
    }
    if (!filter.tag_query.empty()) {
      const auto it = meta_text.find(badge_key(item_rel(item, ""), item.worktree));
      if (it == meta_text.end()) continue;  // no meta text -> no match
      const std::string needle = lower(filter.tag_query);
      bool hit = false;
      for (const std::string& token : it->second) {
        if (lower(token).find(needle) != std::string::npos) { hit = true; break; }
      }
      if (!hit) continue;
    }
    out.push_back(item);
  }
  return out;
}

std::vector<GridItem> filter_items(const std::vector<GridItem>& items, const ItemFilter& filter,
                                   const VerdictIndex& verdicts) {
  return filter_items(items, filter, verdicts, {});
}

std::vector<std::string> breadcrumbs(const std::string& dir) {
  std::vector<std::string> segments;
  size_t begin = 0;
  while (begin <= dir.size()) {
    size_t slash = dir.find('/', begin);
    std::string part = slash == std::string::npos ? dir.substr(begin) : dir.substr(begin, slash - begin);
    if (!part.empty()) segments.push_back(part);
    if (slash == std::string::npos) break;
    begin = slash + 1;
  }
  return segments;
}

std::string parent_dir(const std::string& dir) {
  const size_t slash = dir.find_last_of('/');
  return slash == std::string::npos ? "" : dir.substr(0, slash);
}

std::string join_dir(const std::string& dir, const std::string& name) {
  return dir.empty() ? name : dir + "/" + name;
}

std::string sanitize_dir(const std::string& raw) {
  std::string out;
  for (const std::string& part : breadcrumbs(raw)) {
    if (part == "." || part == "..") continue;
    if (!out.empty()) out += "/";
    out += part;
  }
  return out;
}

bool should_auto_expand(bool include_subfolders, std::size_t own_file_count, std::size_t subfolder_count) {
  if (subfolder_count == 0) return false;
  return include_subfolders || own_file_count == 0;
}

std::vector<MediaFile> prefix_subfolder_files(const std::vector<MediaFile>& sub_files, const std::string& sub_rel) {
  std::vector<MediaFile> out = sub_files;
  for (MediaFile& file : out) file.name = sub_rel.empty() ? file.name : sub_rel + "/" + file.name;
  return out;
}

bool expansion_cap_reached(std::size_t file_count) { return file_count >= kExpandMaxFiles; }

std::string format_mark_notice(const MarkDirResult& result, bool recursive) {
  std::string notice = "Marked " + std::to_string(result.marked) + " new of " + std::to_string(result.files) +
                       " files as read";
  if (recursive) {
    notice += " in " + std::to_string(result.folders) + " folder";
    if (result.folders != 1) notice += "s";
  }
  return notice;
}

std::string url_encode(const std::string& raw) {
  static const char kHex[] = "0123456789ABCDEF";
  std::string out;
  for (unsigned char c : raw) {
    const bool unreserved = std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~';
    if (unreserved) {
      out += static_cast<char>(c);
    } else {
      out += '%';
      out += kHex[c >> 4];
      out += kHex[c & 0x0F];
    }
  }
  return out;
}

std::string gallery_url(const std::string& dir, const std::optional<std::string>& worktree) {
  return with_query("/gallery", {{"dir", dir}, {"worktree", worktree.value_or("")}});
}

std::string media_list_url(Library root, const std::string& dir, const std::optional<std::string>& worktree) {
  return with_query("/media/list", {{"root", library_id(root)},
                                    {"dir", dir},
                                    {"worktree", worktree.value_or("")}});
}

std::string media_verdicts_url(Library root, const std::string& dir, const std::optional<std::string>& worktree) {
  return with_query("/media/verdicts", {{"root", library_id(root)},
                                        {"dir", dir},
                                        {"worktree", worktree.value_or("")}});
}

std::string media_meta_list_url(Library root, const std::string& dir, const std::optional<std::string>& worktree) {
  return with_query("/media/meta/list", {{"root", library_id(root)},
                                         {"dir", dir},
                                         {"worktree", worktree.value_or("")}});
}

std::string media_unreviewed_url(const std::optional<std::string>& worktree) {
  return with_query("/media/unreviewed", {{"worktree", worktree.value_or("")}});
}

std::string media_info_url(Library root, const std::string& rel, const std::optional<std::string>& worktree) {
  return with_query("/media/info", {{"root", library_id(root)},
                                    {"path", rel},
                                    {"worktree", worktree.value_or("")}});
}

std::string media_file_url(Library root, const std::string& rel, const std::optional<std::string>& worktree) {
  return with_query("/media/file", {{"root", library_id(root)},
                                    {"path", rel},
                                    {"worktree", worktree.value_or("")}});
}

std::string gallery_image_url(const std::string& rel, const std::optional<std::string>& worktree, long long version) {
  std::string out = with_query("/gallery/image", {{"path", rel}, {"worktree", worktree.value_or("")}});
  if (version > 0) out += "&v=" + std::to_string(version);
  return out;
}

std::string seen_request_json(Library root, const std::string& rel, const std::optional<std::string>& worktree) {
  JsonValue body = JsonValue::make_object();
  body.object["root"] = JsonValue::make_string(library_id(root));
  body.object["path"] = JsonValue::make_string(rel);
  body.object["worktree"] = json_opt_string(worktree);
  return json_stringify(body);
}

std::string seen_dir_request_json(Library root, const std::string& dir, const std::optional<std::string>& worktree,
                                  bool recursive) {
  JsonValue body = JsonValue::make_object();
  body.object["root"] = JsonValue::make_string(library_id(root));
  body.object["dir"] = JsonValue::make_string(dir);
  body.object["worktree"] = json_opt_string(worktree);
  body.object["recursive"] = JsonValue::make_bool(recursive);
  return json_stringify(body);
}

}  // namespace rp::dashboard::review
