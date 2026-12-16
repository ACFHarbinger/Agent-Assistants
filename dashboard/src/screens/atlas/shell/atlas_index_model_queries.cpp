#include "screens/atlas/shell/atlas_index_model_detail.hpp"

namespace rp::dashboard::atlas_shell {

using namespace detail_atlas_index_model;

namespace {

std::string slugify_heading(std::string_view heading) {
  std::string out;
  for (unsigned char c : heading) {
    if (std::isalnum(c)) {
      out.push_back(static_cast<char>(std::tolower(c)));
    } else if (c == ' ' || c == '-') {
      out.push_back('-');
    }
  }
  return out;
}

}  // namespace

namespace {

// One clause or comma part of a label is mechanics when it names a GDD rule:
// [H] numbers, stages, pair gates ("Field notes gate"), romance-route or parity notes.
bool is_mechanics_segment(std::string_view segment) {
  const std::string lower = to_lower(trim(segment));
  if (lower.empty()) return false;
  static constexpr const char* kTokens[] = {
      "[h]", "pair-gate", "pair gate", "card cost", "deck", "hp ", "damage", "debuff",
      "shield", "mana", "energy", "stage-1", "stage-2", "stage-3", "stage 1", "stage 2",
      "stage 3", "boss 1", "boss 2", "boss 3", "boss 4", "gdd", "romance optional",
      "parity",
  };
  for (const char* tok : kTokens) {
    if (lower.find(tok) != std::string::npos) return true;
  }
  // Pair-gate titles: "Sterile field gate", "Rain on Steel gate".
  const std::string_view gate = " gate";
  return lower.size() > gate.size() &&
         lower.compare(lower.size() - gate.size(), gate.size(), gate) == 0;
}

std::vector<std::string> split_on(std::string_view text, char sep) {
  std::vector<std::string> out;
  size_t start = 0;
  for (size_t i = 0; i <= text.size(); ++i) {
    if (i == text.size() || text[i] == sep) {
      out.push_back(trim(text.substr(start, i - start)));
      start = i + 1;
    }
  }
  return out;
}

}  // namespace

std::string lore_label(std::string_view text) {
  std::string out;
  for (const auto& clause : split_on(text, ';')) {
    std::string kept;
    for (const auto& part : split_on(clause, ',')) {
      if (part.empty() || is_mechanics_segment(part)) continue;
      if (!kept.empty()) kept += ", ";
      kept += part;
    }
    if (kept.empty()) continue;
    if (!out.empty()) out += "; ";
    out += kept;
  }
  return out;
}

bool is_mechanics_text(std::string_view text) {
  for (const auto& clause : split_on(text, ';')) {
    for (const auto& part : split_on(clause, ',')) {
      if (is_mechanics_segment(part)) return true;
    }
  }
  return false;
}

bool is_causeway_member_id(std::string_view region_id) {
  const std::string id = to_lower(region_id);
  return id == "iron_conservatory" || id == "quicksilver_gallery" || id == "annex";
}

std::vector<const AtlasRegion*> causeway_cluster_members(const AtlasIndex& idx) {
  static constexpr const char* kCanonicalOrder[] = {
      "iron_conservatory",
      "quicksilver_gallery",
      "annex",
  };
  std::vector<const AtlasRegion*> out;
  std::set<std::string> seen;
  for (const char* id : kCanonicalOrder) {
    if (const auto* r = find_region(idx, id)) {
      out.push_back(r);
      seen.insert(r->id);
    }
  }
  // Include any additional regions clustered closely on the Causeway island.
  for (const auto& r : idx.regions) {
    if (seen.count(r.id) || !r.has_uv) continue;
    const double du = r.world_u - 0.608;
    const double dv = r.world_v - 0.254;
    if (std::hypot(du, dv) <= 0.045) {
      out.push_back(&r);
      seen.insert(r.id);
    }
  }
  return out;
}

std::vector<CharacterRegionLink> regions_for_character(const AtlasIndex& idx,
                                                       std::string_view character_id) {
  std::vector<CharacterRegionLink> out;
  const std::string cid = to_lower(character_id);
  if (cid.empty()) return out;

  std::set<std::string> seen;
  if (const auto* ch = find_character(idx, cid)) {
    for (const auto& l : ch->links) {
      const std::string key = to_lower(l.region_id) + "|" + to_lower(l.role);
      if (seen.insert(key).second) out.push_back(l);
    }
  }
  for (const auto& r : idx.regions) {
    for (const auto& cl : r.characters) {
      if (to_lower(cl.character_id) != cid) continue;
      const std::string key = to_lower(r.id) + "|" + to_lower(cl.role);
      if (seen.insert(key).second) {
        CharacterRegionLink back;
        back.region_id = r.id;
        back.role = cl.role;
        back.confidence = cl.confidence;
        back.source = cl.source;
        out.push_back(std::move(back));
      }
    }
  }
  return out;
}

std::vector<const AtlasGraphEdge*> edges_for_entity(const AtlasIndex& idx,
                                                    std::string_view entity_id) {
  std::vector<const AtlasGraphEdge*> out;
  const std::string eid = to_lower(entity_id);
  if (eid.empty()) return out;
  for (const auto& e : idx.graph_edges) {
    if (to_lower(e.from) == eid || to_lower(e.to) == eid) {
      out.push_back(&e);
    }
  }
  return out;
}

std::vector<const AtlasFaction*> factions_for_character(const AtlasIndex& idx,
                                                        std::string_view character_id) {
  std::vector<const AtlasFaction*> out;
  const std::string cid = to_lower(character_id);
  if (cid.empty()) return out;
  for (const auto& f : idx.factions) {
    for (const auto& m : f.members) {
      if (to_lower(m) == cid) {
        out.push_back(&f);
        break;
      }
    }
  }
  return out;
}

AtlasRoute parse_atlas_route(const rp::dashboard::NavigationRequest& req) {
  AtlasRoute route;
  if (auto it = req.params.find("view"); it != req.params.end()) {
    const std::string raw = trim(it->second);
    const std::string low = to_lower(raw);
    if (low == "graph") {
      route.view = AtlasViewMode::Graph;
      route.has_view_mode = true;
    } else if (low == "map") {
      route.view = AtlasViewMode::Map;
      route.has_view_mode = true;
    } else if (!raw.empty()) {
      route.saved_view_name = raw;
    }
  }
  if (auto it = req.params.find("pin"); it != req.params.end()) {
    route.pin_id = trim(it->second);
  }
  if (auto it = req.params.find("who"); it != req.params.end()) {
    route.who_id = trim(it->second);
  }
  return route;
}

std::string format_atlas_pin_uri(std::string_view pin_id, AtlasViewMode view) {
  rp::dashboard::NavigationRequest req;
  req.screen_id = "atlas";
  if (!pin_id.empty()) req.params["pin"] = std::string(pin_id);
  if (view == AtlasViewMode::Graph) req.params["view"] = "graph";
  return rp::dashboard::format_navigation_uri(req);
}

std::string format_atlas_character_uri(std::string_view who_id, AtlasViewMode view) {
  rp::dashboard::NavigationRequest req;
  req.screen_id = "atlas";
  if (!who_id.empty()) req.params["who"] = std::string(who_id);
  if (view == AtlasViewMode::Graph) req.params["view"] = "graph";
  return rp::dashboard::format_navigation_uri(req);
}

std::filesystem::path host_repo_root(const std::filesystem::path& configured) {
  const auto marker =
      std::filesystem::path("game") / "data" / "world_map" / "world_map.json";
  auto holds_map = [&](const std::filesystem::path& root) {
    if (root.empty()) return false;
    std::error_code ec;
    return std::filesystem::is_regular_file(root / marker, ec);
  };
  if (holds_map(configured)) return configured;

  std::filesystem::path cursor = configured;
  for (int i = 0; i < 8 && !cursor.empty(); ++i) {
    const auto parent = cursor.parent_path();
    if (parent.empty() || parent == cursor) break;
    cursor = parent;
    if (holds_map(cursor)) return cursor;
  }

  for (const char* key : {"ROGUE_PLAY_HOST_ROOT", "ROGUE_PLAY_REPO"}) {
    const char* env = std::getenv(key);
    if (env == nullptr || env[0] == '\0') continue;
    const std::filesystem::path root(env);
    if (holds_map(root)) return root;
  }
  return configured;
}

ResolvedSourcePath resolve_source_path(const std::filesystem::path& repo_root,
                                       std::string_view relative_file) {
  ResolvedSourcePath res;
  const std::string cleaned = trim(relative_file);
  if (cleaned.empty()) {
    res.reason = "No cited source file on this entry.";
    return res;
  }
  if (cleaned[0] == '/' || cleaned[0] == '\\' || cleaned[0] == '~') {
    res.reason = "Source path is outside the repo (box-only/absolute path): " + cleaned;
    return res;
  }
  const std::filesystem::path rel(cleaned);
  for (const auto& part : rel) {
    if (part == "..") {
      res.reason = "Refused parent-directory traversal in source path.";
      return res;
    }
  }
  if (repo_root.empty()) {
    res.reason = "Repository root is not configured.";
    return res;
  }

  std::error_code ec;
  const std::filesystem::path canonical_root = std::filesystem::weakly_canonical(repo_root, ec);
  const std::filesystem::path candidate =
      std::filesystem::weakly_canonical(canonical_root / rel, ec);
  if (ec) {
    res.reason = "Failed to resolve source path inside repository.";
    return res;
  }
  const std::string root_str = canonical_root.string();
  const std::string cand_str = candidate.string();
  if (cand_str != root_str &&
      (cand_str.size() <= root_str.size() || cand_str.compare(0, root_str.size(), root_str) != 0 ||
       cand_str[root_str.size()] != std::filesystem::path::preferred_separator)) {
    res.reason = "Source path resolves outside repository root.";
    return res;
  }

  res.ok = true;
  res.absolute_path = candidate;
  res.exists = std::filesystem::is_regular_file(candidate, ec);
  if (!res.exists) {
    res.reason = "Cited file not found in checkout: " + cleaned;
  }
  return res;
}

int locate_source_line(const std::filesystem::path& file_path, const SourceRef& ref) {
  if (ref.line > 0) return ref.line;
  std::ifstream in(file_path);
  if (!in.is_open()) return 1;

  std::string target_anchor = ref.anchor;
  if (!target_anchor.empty() && target_anchor[0] == '#') target_anchor.erase(0, 1);
  target_anchor = to_lower(target_anchor);

  const std::string quote_lower = to_lower(trim(ref.quote));

  int anchor_line = 0;
  int quote_line = 0;
  std::string line;
  int lineno = 0;
  while (std::getline(in, line)) {
    ++lineno;
    if (quote_line == 0 && !quote_lower.empty()) {
      if (to_lower(line).find(quote_lower) != std::string::npos) {
        quote_line = lineno;
      }
    }
    if (anchor_line == 0 && !target_anchor.empty() && !line.empty() && line[0] == '#') {
      size_t p = 0;
      while (p < line.size() && (line[p] == '#' || line[p] == ' ')) ++p;
      if (slugify_heading(line.substr(p)) == target_anchor) {
        anchor_line = lineno;
      }
    }
    if (quote_line > 0 && (target_anchor.empty() || anchor_line > 0)) break;
  }
  if (quote_line > 0) return quote_line;
  if (anchor_line > 0) return anchor_line;
  return 1;
}

std::string format_lore_fetch_error(int http_status, std::string_view transport_error,
                                    std::string_view raw_body) {
  if (http_status == 0) {
    const std::string err = trim(transport_error);
    return "Control server unreachable while loading /lore/index" +
           (err.empty() ? "." : (": " + err));
  }
  // Extract JSON {"error": "..."} if present without crashing on non-JSON bodies.
  JsonValue body;
  std::string parse_err;
  if (!raw_body.empty() && JsonParser(raw_body).parse(body, &parse_err) && body.is_object()) {
    if (const auto* err = body.get("error"); err && err->is_string() && !err->as_string().empty()) {
      return "Lore index error (HTTP " + std::to_string(http_status) + "): " + err->as_string();
    }
    if (const auto* detail = body.get("detail");
        detail && detail->is_string() && !detail->as_string().empty()) {
      return "Lore index error (HTTP " + std::to_string(http_status) +
             "): " + detail->as_string();
    }
  }
  return "Failed to load /lore/index (HTTP " + std::to_string(http_status) + ").";
}

}  // namespace rp::dashboard::atlas_shell
