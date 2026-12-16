#include "screens/atlas/buildings/atlas_building_model.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <utility>

#include "screens/atlas/buildings/atlas_building_model_detail.hpp"
#include "screens/atlas/common/atlas_json.hpp"

namespace rp::dashboard::atlas_buildings {

namespace {

using namespace detail_building_model;

using rp::dashboard::atlas_json::JsonParser;
using rp::dashboard::atlas_json::JsonValue;

}  // namespace

bool is_lod_or_kit_stem(std::string_view stem) {
  const std::string s(stem);
  if (s == "surroundings" || s == "street_surroundings" || s == "_kit") return true;
  const auto ends_with = [&](std::string_view suf) {
    return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf.data()) == 0;
  };
  return ends_with("_lod0") || ends_with("_lod1") || ends_with("_lod2");
}

std::string sanitize_slug(std::string_view raw) {
  std::string out;
  for (unsigned char c : raw) {
    if (std::isalnum(c) || c == '_' || c == '-') {
      out.push_back(static_cast<char>(std::tolower(c)));
    }
  }
  return out;
}

std::string humanize_slug(std::string_view slug) {
  std::string out;
  bool cap = true;
  for (unsigned char c : slug) {
    if (c == '_' || c == '-' || c == ' ') {
      if (!out.empty() && out.back() != ' ') out.push_back(' ');
      cap = true;
    } else if (std::isalnum(c)) {
      out.push_back(static_cast<char>(cap ? std::toupper(c) : std::tolower(c)));
      cap = false;
    }
  }
  return out.empty() ? std::string("Untitled Building") : out;
}

std::filesystem::path resolve_default_data_root() {
  if (const char* env = std::getenv("ROGUE_PLAY_DATA"); env && *env) {
    return std::filesystem::path(env);
  }
  if (const char* home = std::getenv("HOME"); home && *home) {
    return std::filesystem::path(home) / "RoguePlay-Data";
  }
  return {};
}

std::filesystem::path resolve_models_override_root() {
  const char* env = std::getenv(kModelsOverrideEnv);
  if (!env || !*env) return {};
  const std::filesystem::path p(env);
  std::error_code ec;
  if (!std::filesystem::is_directory(p, ec)) return {};
  return p;
}

std::string provenance_label(ProvenanceKind kind) {
  switch (kind) {
    case ProvenanceKind::StagedPreview:
      return "staged preview (RP_ATLAS_MODELS_DIR, not for game/)";
    case ProvenanceKind::NcInternalOnly:
      return "nc_internal_only (not for game/)";
    case ProvenanceKind::RepoCleared:
      return "repo-tracked (cleared)";
    case ProvenanceKind::Unknown:
      return "provenance: ?";
  }
  return "provenance: ?";
}

std::string lighting_preset_label(LightingPreset preset) {
  switch (preset) {
    case LightingPreset::Moonlit:
      return "Moonlit";
    case LightingPreset::WarmSalon:
      return "Warm Salon";
    case LightingPreset::Clay:
      return "Clay";
    case LightingPreset::Dusk:
      return "Dusk";
  }
  return "Moonlit";
}

CameraAngles camera_view_preset_angles(CameraViewPreset preset) {
  switch (preset) {
    case CameraViewPreset::Iso:
      return {32.0, 22.0};
    case CameraViewPreset::Front:
      return {0.0, 0.0};
    case CameraViewPreset::Back:
      return {180.0, 0.0};
    case CameraViewPreset::Left:
      return {-90.0, 0.0};
    case CameraViewPreset::Right:
      return {90.0, 0.0};
    case CameraViewPreset::Top:
      return {0.0, TurntableCamera3D::kMaxPitchDeg};
  }
  return {32.0, 22.0};
}

std::string camera_view_preset_label(CameraViewPreset preset) {
  switch (preset) {
    case CameraViewPreset::Iso:
      return "Iso";
    case CameraViewPreset::Front:
      return "Front";
    case CameraViewPreset::Back:
      return "Back";
    case CameraViewPreset::Left:
      return "Left";
    case CameraViewPreset::Right:
      return "Right";
    case CameraViewPreset::Top:
      return "Top";
  }
  return "Iso";
}

bool matches_building_filter(const BuildingEntry& entry, std::string_view query) {
  std::size_t start = 0;
  while (start < query.size() && std::isspace(static_cast<unsigned char>(query[start]))) {
    ++start;
  }
  std::size_t end = query.size();
  while (end > start && std::isspace(static_cast<unsigned char>(query[end - 1]))) {
    --end;
  }
  if (start >= end) return true;

  const std::string needle = to_lower(query.substr(start, end - start));
  if (to_lower(entry.title).find(needle) != std::string::npos) return true;
  if (to_lower(entry.id).find(needle) != std::string::npos) return true;
  if (!entry.kind.empty() && to_lower(entry.kind).find(needle) != std::string::npos) return true;
  if (!entry.file_path.empty() &&
      to_lower(entry.file_path.filename().string()).find(needle) != std::string::npos) {
    return true;
  }
  return false;
}

std::vector<int> filter_building_indices(const RegionBuildingsCatalog& catalog,
                                         std::string_view query) {
  std::vector<int> indices;
  indices.reserve(catalog.buildings.size());
  for (std::size_t i = 0; i < catalog.buildings.size(); ++i) {
    if (matches_building_filter(catalog.buildings[i], query)) {
      indices.push_back(static_cast<int>(i));
    }
  }
  return indices;
}

std::string display_building_confidence(std::string_view raw_confidence) {
  const std::string c = to_lower(raw_confidence);
  if (c == "overseer") return "Overseer";
  if (c == "overseer_reviewed") return "Reviewed";
  if (c == "doc") return "Doc";
  if (c == "inferred") return "Inferred";
  if (c == "drafted") return "Drafted";
  if (c == "open") return "Open (?)";
  return "?";
}

bool load_world_map_buildings(const std::filesystem::path& world_map_json,
                              std::string_view region_id, std::vector<BuildingEntry>& out,
                              std::string* region_title_out, std::string* region_pconf_out,
                              std::string* region_cconf_out) {
  out.clear();
  const std::string rid = sanitize_slug(region_id);
  if (rid.empty() || world_map_json.empty()) return false;
  std::error_code ec;
  if (!std::filesystem::is_regular_file(world_map_json, ec)) return false;

  std::ifstream in(world_map_json);
  if (!in.is_open()) return false;
  std::ostringstream ss;
  ss << in.rdbuf();

  JsonValue root;
  std::string err;
  if (!JsonParser(ss.str()).parse(root, &err) || !root.is_object()) return false;

  const JsonValue* regions = nullptr;
  if (const auto* cont = root.get("continent"); cont && cont->is_object()) {
    regions = cont->get("regions");
  }
  if (!regions) regions = root.get("regions");
  if (!regions || !regions->is_array()) return false;

  for (const auto& reg : *regions->as_array()) {
    if (!reg.is_object()) continue;
    if (sanitize_slug(reg.str_or("id")) != rid) continue;
    if (region_title_out && region_title_out->empty()) *region_title_out = reg.str_or("title");
    if (region_pconf_out && region_pconf_out->empty()) {
      *region_pconf_out = reg.str_or("placement_confidence");
    }
    if (region_cconf_out && region_cconf_out->empty()) {
      *region_cconf_out = reg.str_or("coord_confidence");
    }
    const auto* blds = reg.get("buildings");
    if (!blds || !blds->is_array()) return true;
    for (const auto& item : *blds->as_array()) {
      if (!item.is_object()) continue;
      BuildingEntry e;
      e.region_id = rid;
      e.id = sanitize_slug(item.str_or("id"));
      if (e.id.empty()) continue;
      e.title = item.str_or("title");
      if (e.title.empty()) e.title = humanize_slug(e.id);
      e.placement_confidence = item.str_or("placement_confidence");
      e.coord_confidence = item.str_or("coord_confidence");
      e.source = item.str_or("source");
      e.kind = item.str_or("kind");
      e.provenance = ProvenanceKind::NcInternalOnly;
      e.display_path = "$ROGUE_PLAY_DATA/atlas/models/" + rid + "/" + e.id + ".glb";
      e.status_note = "No glTF model linked yet";
      if (const JsonValue* uv = item.get("world_uv"); uv && uv->is_array()) {
        const auto* arr = uv->as_array();
        if (arr && arr->size() >= 2 && (*arr)[0].is_number() && (*arr)[1].is_number()) {
          e.world_u = (*arr)[0].as_double();
          e.world_v = (*arr)[1].as_double();
          e.has_world_uv = std::isfinite(e.world_u) && std::isfinite(e.world_v);
        }
      }
      out.push_back(std::move(e));
    }
    return true;
  }
  return false;
}

bool load_all_world_map_buildings(const std::filesystem::path& world_map_json,
                                  std::vector<BuildingEntry>& out) {
  out.clear();
  std::error_code ec;
  if (world_map_json.empty() || !std::filesystem::is_regular_file(world_map_json, ec)) {
    return false;
  }
  std::ifstream in(world_map_json);
  if (!in.is_open()) return false;
  std::ostringstream ss;
  ss << in.rdbuf();
  JsonValue root;
  std::string err;
  if (!JsonParser(ss.str()).parse(root, &err) || !root.is_object()) return false;

  const JsonValue* regions = nullptr;
  if (const auto* cont = root.get("continent"); cont && cont->is_object()) {
    regions = cont->get("regions");
  }
  if (!regions) regions = root.get("regions");
  if (!regions || !regions->is_array()) return false;

  bool any = false;
  for (const auto& reg : *regions->as_array()) {
    if (!reg.is_object()) continue;
    const std::string rid = sanitize_slug(reg.str_or("id"));
    if (rid.empty()) continue;
    std::vector<BuildingEntry> part;
    if (!load_world_map_buildings(world_map_json, rid, part)) continue;
    any = true;
    out.insert(out.end(), part.begin(), part.end());
  }
  return any;
}

int find_building_index(const RegionBuildingsCatalog& catalog, std::string_view building_id) {
  const std::string target = sanitize_slug(building_id);
  if (target.empty()) return -1;
  for (std::size_t i = 0; i < catalog.buildings.size(); ++i) {
    if (catalog.buildings[i].id == target) return static_cast<int>(i);
  }
  return -1;
}

int ensure_building_entry(RegionBuildingsCatalog& catalog, std::string_view building_id,
                          std::string_view title_override,
                          std::string_view placement_confidence_override,
                          std::string_view coord_confidence_override,
                          std::string_view source_override) {
  const std::string bid = sanitize_slug(building_id);
  if (bid.empty()) return -1;

  const int existing = find_building_index(catalog, bid);
  if (existing >= 0) {
    auto& e = catalog.buildings[static_cast<std::size_t>(existing)];
    if (!title_override.empty() && (e.title.empty() || e.title == humanize_slug(e.id))) {
      e.title = std::string(title_override);
    }
    if (!placement_confidence_override.empty() && e.placement_confidence.empty()) {
      e.placement_confidence = std::string(placement_confidence_override);
    }
    if (!coord_confidence_override.empty() && e.coord_confidence.empty()) {
      e.coord_confidence = std::string(coord_confidence_override);
    }
    if (!source_override.empty() && e.source.empty()) {
      e.source = std::string(source_override);
    }
    return existing;
  }

  BuildingEntry pending;
  pending.region_id = catalog.region_id;
  pending.id = bid;
  pending.title = title_override.empty() ? humanize_slug(bid) : std::string(title_override);
  pending.provenance = ProvenanceKind::NcInternalOnly;
  pending.placement_confidence = std::string(placement_confidence_override);
  pending.coord_confidence = std::string(coord_confidence_override);
  pending.source = std::string(source_override);
  pending.display_path =
      "$ROGUE_PLAY_DATA/atlas/models/" +
      (catalog.region_id.empty() ? std::string("<region>") : catalog.region_id) + "/" + bid +
      ".glb";
  pending.status_note = "No glTF model linked yet";
  pending.has_model = false;
  catalog.buildings.push_back(std::move(pending));
  return static_cast<int>(catalog.buildings.size() - 1);
}

}  // namespace rp::dashboard::atlas_buildings
