#include "screens/atlas/shell/atlas_changes_model_detail.hpp"

namespace rp::dashboard::atlas_shell {

using namespace detail_atlas_changes_model;

namespace {

std::string url_encode_query_value(std::string_view sv) {
  std::string out;
  out.reserve(sv.size());
  for (unsigned char c : sv) {
    const bool safe = std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~' || c == '^';
    if (safe) {
      out.push_back(static_cast<char>(c));
    } else {
      char buf[4];
      std::snprintf(buf, sizeof(buf), "%%%02X", static_cast<unsigned>(c));
      out += buf;
    }
  }
  return out;
}

bool parse_commit_obj(const JsonValue* val, LoreCommitInfo& out) {
  if (!val || !val->is_object()) return false;
  out.sha = val->str_or("sha");
  if (out.sha.empty()) out.sha = val->str_or("commit");
  out.date = val->str_or("date");
  out.author = val->str_or("author");
  out.subject = val->str_or("subject");
  return !out.sha.empty() || !out.subject.empty();
}

}  // namespace

const LoreEntityLastChange* LoreEntityChangesFeed::find_entity(std::string_view id,
                                                               std::string_view kind_hint) const {
  if (id.empty()) return nullptr;
  const std::string needle = to_lower(trim(id));
  const std::string kneedle = to_lower(trim(kind_hint));

  const LoreEntityLastChange* fallback = nullptr;
  for (const auto& e : entities) {
    if (to_lower(e.id) != needle) continue;
    if (kneedle.empty() || to_lower(e.kind) == kneedle) return &e;
    if (!fallback) fallback = &e;
  }
  return fallback;
}

bool parse_lore_entity_changes_json(std::string_view json_text, LoreEntityChangesFeed& out,
                                    std::string* error_out) {
  JsonValue root;
  JsonParser parser(json_text);
  if (!parser.parse(root, error_out)) return false;
  if (!root.is_object()) {
    if (error_out) *error_out = "lore changes root must be a JSON object";
    return false;
  }
  const auto* ents = root.get("entities");
  if (!ents || !ents->is_array()) {
    if (error_out) *error_out = "lore changes payload missing 'entities' array";
    return false;
  }

  LoreEntityChangesFeed parsed;
  parsed.head = root.str_or("head");
  for (const auto& item : *ents->as_array()) {
    if (!item.is_object()) continue;
    LoreEntityLastChange row;
    row.id = item.str_or("id");
    row.kind = item.str_or("kind");
    row.source_file = item.str_or("source_file");
    LoreCommitInfo ci;
    if (parse_commit_obj(item.get("last_commit"), ci)) {
      row.last_commit = std::move(ci);
    }
    if (!row.id.empty()) parsed.entities.push_back(std::move(row));
  }
  out = std::move(parsed);
  return true;
}

bool parse_lore_recent_changes_json(std::string_view json_text, LoreRecentChangesFeed& out,
                                    std::string* error_out) {
  JsonValue root;
  JsonParser parser(json_text);
  if (!parser.parse(root, error_out)) return false;
  if (!root.is_object()) {
    if (error_out) *error_out = "lore recent changes root must be a JSON object";
    return false;
  }
  const auto* arr = root.get("changes");
  if (!arr || !arr->is_array()) {
    if (error_out) *error_out = "lore recent changes payload missing 'changes' array";
    return false;
  }

  LoreRecentChangesFeed parsed;
  parsed.since = root.str_or("since");
  parsed.head = root.str_or("head");
  for (const auto& item : *arr->as_array()) {
    if (!item.is_object()) continue;
    LoreChangeEntry entry;
    entry.commit = item.str_or("commit");
    if (entry.commit.empty()) entry.commit = item.str_or("sha");
    entry.date = item.str_or("date");
    entry.author = item.str_or("author");
    entry.subject = item.str_or("subject");
    if (const auto* files = item.get("files"); files && files->is_array()) {
      for (const auto& f : *files->as_array()) {
        if (f.is_string() && !f.as_string().empty()) {
          entry.files.push_back(f.as_string());
        }
      }
    }
    if (const auto* ents = item.get("entities"); ents && ents->is_array()) {
      for (const auto& ev : *ents->as_array()) {
        if (!ev.is_object()) continue;
        LoreChangedEntityRef ref;
        ref.id = ev.str_or("id");
        ref.kind = ev.str_or("kind");
        if (!ref.id.empty()) entry.entities.push_back(std::move(ref));
      }
    }
    if (!entry.commit.empty() || !entry.subject.empty()) {
      parsed.changes.push_back(std::move(entry));
    }
  }
  out = std::move(parsed);
  return true;
}

bool is_iso_date_string(std::string_view raw) {
  const std::string s = trim(raw);
  if (s.size() != 10) return false;
  if (s[4] != '-' || s[7] != '-') return false;
  for (size_t i : {0u, 1u, 2u, 3u, 5u, 6u, 8u, 9u}) {
    if (!std::isdigit(static_cast<unsigned char>(s[i]))) return false;
  }
  const int month = (s[5] - '0') * 10 + (s[6] - '0');
  const int day = (s[8] - '0') * 10 + (s[9] - '0');
  return month >= 1 && month <= 12 && day >= 1 && day <= 31;
}

SinceQueryPlan build_since_query_plan(std::string_view raw_input,
                                      std::string_view date_window_rev) {
  SinceQueryPlan plan;
  plan.raw_input = trim(raw_input);
  if (plan.raw_input.empty()) {
    plan.raw_input = "HEAD~20";
  }

  if (is_iso_date_string(plan.raw_input)) {
    plan.kind = SinceQueryKind::IsoDate;
    plan.date_cutoff = plan.raw_input;
    plan.request_since = trim(date_window_rev);
    if (plan.request_since.empty()) plan.request_since = "HEAD~200";
  } else {
    plan.kind = SinceQueryKind::Revision;
    plan.request_since = plan.raw_input;
  }
  plan.route = "/lore/changes?since=" + url_encode_query_value(plan.request_since);
  return plan;
}

std::vector<LoreChangeEntry> filter_changes_since_date(const std::vector<LoreChangeEntry>& entries,
                                                       std::string_view iso_date_yyyy_mm_dd) {
  const std::string cutoff = trim(iso_date_yyyy_mm_dd);
  if (!is_iso_date_string(cutoff)) return entries;

  std::vector<LoreChangeEntry> out;
  for (const auto& e : entries) {
    if (e.date.size() >= 10 && e.date.compare(0, 10, cutoff) >= 0) {
      out.push_back(e);
    }
  }
  return out;
}

bool is_entityless_change(const LoreChangeEntry& entry) { return entry.entities.empty(); }

ChangeFileCategory classify_lore_change_file(std::string_view path) {
  std::string norm = to_lower(trim(path));
  for (char& ch : norm) {
    if (ch == '\\') ch = '/';
  }
  if (norm.empty()) return ChangeFileCategory::All;

  if (norm == "world_map.json" ||
      (norm.size() >= 15 && norm.compare(norm.size() - 15, 15, "/world_map.json") == 0)) {
    return ChangeFileCategory::WorldMap;
  }
  if (norm.rfind("docs/design/bibles/", 0) == 0 ||
      norm.find("/bibles/") != std::string::npos ||
      norm == "lore_bible.md" ||
      (norm.size() >= 14 && norm.compare(norm.size() - 14, 14, "/lore_bible.md") == 0)) {
    return ChangeFileCategory::LoreBible;
  }
  if (norm.rfind("docs/design/characters/", 0) == 0 ||
      norm.find("/characters/") != std::string::npos ||
      (norm.size() >= 9 && norm.compare(norm.size() - 9, 9, "_brief.md") == 0)) {
    return ChangeFileCategory::Briefs;
  }
  return ChangeFileCategory::All;
}

bool change_matches_file_category(const LoreChangeEntry& entry, ChangeFileCategory category) {
  if (category == ChangeFileCategory::All) return true;
  for (const auto& f : entry.files) {
    if (classify_lore_change_file(f) == category) return true;
  }
  return false;
}

std::string change_file_category_id(ChangeFileCategory category) {
  switch (category) {
    case ChangeFileCategory::All:
      return "all";
    case ChangeFileCategory::LoreBible:
      return "lore_bible";
    case ChangeFileCategory::Briefs:
      return "briefs";
    case ChangeFileCategory::WorldMap:
      return "world_map";
  }
  return "all";
}

ChangeFileCategory parse_change_file_category(std::string_view raw) {
  const std::string s = to_lower(trim(raw));
  if (s == "lore_bible" || s == "bible" || s == "lore bible") {
    return ChangeFileCategory::LoreBible;
  }
  if (s == "briefs" || s == "brief" || s == "characters") {
    return ChangeFileCategory::Briefs;
  }
  if (s == "world_map" || s == "world_map.json" || s == "worldmap") {
    return ChangeFileCategory::WorldMap;
  }
  return ChangeFileCategory::All;
}

std::string change_file_category_label(ChangeFileCategory category) {
  switch (category) {
    case ChangeFileCategory::All:
      return "All files";
    case ChangeFileCategory::LoreBible:
      return "Lore bible";
    case ChangeFileCategory::Briefs:
      return "Briefs";
    case ChangeFileCategory::WorldMap:
      return "world_map.json";
  }
  return "All files";
}

bool change_matches_entity(const LoreChangeEntry& entry,
                           std::string_view entity_id,
                           std::string_view entity_kind) {
  const std::string want_id = to_lower(trim(entity_id));
  if (want_id.empty()) return true;
  const std::string want_kind = to_lower(trim(entity_kind));
  for (const auto& ref : entry.entities) {
    if (to_lower(trim(ref.id)) != want_id) continue;
    if (!want_kind.empty() && to_lower(trim(ref.kind)) != want_kind) continue;
    return true;
  }
  return false;
}

bool change_matches_author(const LoreChangeEntry& entry, std::string_view author) {
  const std::string want = to_lower(trim(author));
  if (want.empty()) return true;
  return to_lower(trim(entry.author)) == want;
}

bool has_active_changes_filters(const ChangesFilterOptions& opts) {
  return !trim(opts.entity_id).empty() || !trim(opts.author).empty() ||
         opts.file_category != ChangeFileCategory::All;
}

ChangesFilterResult filter_lore_changes(const std::vector<LoreChangeEntry>& entries,
                                        const ChangesFilterOptions& opts,
                                        std::string_view date_cutoff_yyyy_mm_dd) {
  const std::vector<LoreChangeEntry> windowed =
      is_iso_date_string(date_cutoff_yyyy_mm_dd)
          ? filter_changes_since_date(entries, date_cutoff_yyyy_mm_dd)
          : entries;

  ChangesFilterResult res;
  res.total_in_window = windowed.size();
  const std::string want_entity = trim(opts.entity_id);
  const std::string want_kind = trim(opts.entity_kind);
  const std::string want_author = trim(opts.author);

  for (const auto& e : windowed) {
    const bool entityless = is_entityless_change(e);
    if (entityless) {
      ++res.entityless_in_window;
      if (!opts.show_entityless) {
        ++res.hidden_entityless;
        continue;
      }
    }
    if (!want_entity.empty() && !change_matches_entity(e, want_entity, want_kind)) {
      continue;
    }
    if (!want_author.empty() && !change_matches_author(e, want_author)) {
      continue;
    }
    if (opts.file_category != ChangeFileCategory::All &&
        !change_matches_file_category(e, opts.file_category)) {
      continue;
    }
    res.entries.push_back(e);
  }
  return res;
}

std::vector<std::string> collect_distinct_authors(const std::vector<LoreChangeEntry>& entries) {
  std::vector<std::string> out;
  std::vector<std::string> seen_lower;
  for (const auto& e : entries) {
    const std::string a = trim(e.author);
    if (a.empty()) continue;
    const std::string low = to_lower(a);
    if (std::find(seen_lower.begin(), seen_lower.end(), low) == seen_lower.end()) {
      seen_lower.push_back(low);
      out.push_back(a);
    }
  }
  std::sort(out.begin(), out.end(), [](const std::string& a, const std::string& b) {
    const std::string la = to_lower(a);
    const std::string lb = to_lower(b);
    if (la != lb) return la < lb;
    return a < b;
  });
  return out;
}

}  // namespace rp::dashboard::atlas_shell
