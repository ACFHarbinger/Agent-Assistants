#include "atlas_model.hpp"

#include "atlas_model_detail.hpp"
#include "screens/atlas/common/atlas_json.hpp"

#include <cmath>
#include <variant>

namespace rp::dashboard::atlas {

namespace {

using JsonVal = rp::dashboard::atlas_json::JsonValue;
using rp::dashboard::atlas_json::JsonParser;

bool parse_uv_pair(const JsonVal* arr_val, double& u_out, double& v_out) {
  if (!arr_val || !arr_val->is_array()) return false;
  const auto* arr = arr_val->as_array();
  if (arr->size() < 2 || !(*arr)[0].is_number() || !(*arr)[1].is_number()) return false;
  u_out = std::get<double>((*arr)[0].data);
  v_out = std::get<double>((*arr)[1].data);
  return std::isfinite(u_out) && std::isfinite(v_out);
}

bool parse_size_pair(const JsonVal* arr_val, int& w_out, int& h_out) {
  if (!arr_val || !arr_val->is_array()) return false;
  const auto* arr = arr_val->as_array();
  if (arr->size() < 2 || !(*arr)[0].is_number() || !(*arr)[1].is_number()) return false;
  w_out = static_cast<int>(std::llround(std::get<double>((*arr)[0].data)));
  h_out = static_cast<int>(std::llround(std::get<double>((*arr)[1].data)));
  return w_out > 0 && h_out > 0;
}

MapPin parse_region_entry(const JsonVal& r, int default_priority) {
  MapPin p;
  p.id = r.str_or("id");
  p.region_id = p.id;
  p.title = r.str_or("title", p.id);
  p.description = r.str_or("description");
  p.source = r.str_or("source");
  parse_uv_pair(r.get("world_uv"), p.u, p.v);
  p.placement_confidence = parse_placement_confidence(r.str_or("placement_confidence", "open"));
  p.coord_confidence = parse_coord_confidence(r.str_or("coord_confidence", "unknown"));
  p.zoom_band = parse_zoom_band(r.str_or("zoom_band", "world"));
  p.priority = r.int_or("priority", default_priority);

  if (const JsonVal* aliases = r.get("aliases"); aliases && aliases->is_array()) {
    for (const JsonVal& a : *aliases->as_array()) {
      if (a.is_string()) p.aliases.push_back(std::get<std::string>(a.data));
    }
  }
  if (const JsonVal* chars = r.get("characters"); chars && chars->is_array()) {
    for (const JsonVal& c : *chars->as_array()) {
      if (c.is_object()) {
        CharacterLink link;
        link.id = c.str_or("id");
        link.role = c.str_or("role", "");  // null -> ""
        link.source = c.str_or("source");
        link.confidence = c.str_or("confidence", link.role.empty() ? "untyped" : "doc");
        if (!link.id.empty()) p.characters.push_back(std::move(link));
      } else if (c.is_string()) {
        CharacterLink link;
        link.id = std::get<std::string>(c.data);
        link.confidence = "untyped";
        if (!link.id.empty()) p.characters.push_back(std::move(link));
      }
    }
  }
  if (const JsonVal* bldgs = r.get("buildings"); bldgs && bldgs->is_array()) {
    for (const JsonVal& b : *bldgs->as_array()) {
      if (!b.is_object()) continue;
      MapBuilding mb;
      mb.id = b.str_or("id");
      mb.region_id = p.id;
      mb.title = b.str_or("title", mb.id);
      mb.source = b.str_or("source");
      mb.kind = parse_building_kind(b.str_or("kind", ""));
      if (mb.id.empty() || !parse_uv_pair(b.get("world_uv"), mb.u, mb.v)) continue;
      mb.placement_confidence = parse_placement_confidence(b.str_or("placement_confidence", "open"));
      mb.coord_confidence = parse_coord_confidence(b.str_or("coord_confidence", "unknown"));
      p.buildings.push_back(std::move(mb));
    }
  }
  return p;
}

MapCharacterInfo parse_character_entry(const JsonVal& c) {
  MapCharacterInfo info;
  info.id = c.str_or("id");
  info.name = c.str_or("name", info.id);
  info.kind = c.str_or("kind");
  info.confidence = c.str_or("confidence", "open");
  if (const JsonVal* p = c.get("portrait"); p && p->is_object()) {
    if (const JsonVal* av = p->get("available"); av && av->is_bool()) {
      info.portrait.available = std::get<bool>(av->data);
    }
    info.portrait.path = p->str_or("path");
    info.portrait.tier = p->str_or("tier");  // null -> ""
    info.portrait.url_thumb = p->str_or("url_thumb");
    info.portrait.url_full = p->str_or("url_full");
    if (const JsonVal* src = p->get("source"); src && src->is_object()) {
      info.portrait.source_file = src->str_or("file");
    }
  }
  return info;
}

}  // namespace

BuildingKind parse_building_kind(std::string_view raw) {
  const std::string k = to_lower_ascii(trim_ascii(raw));
  if (k == "academy") return BuildingKind::Academy;
  if (k == "courtyard") return BuildingKind::Courtyard;
  if (k == "salon") return BuildingKind::Salon;
  if (k == "gallery") return BuildingKind::Gallery;
  if (k == "compound") return BuildingKind::Compound;
  if (k == "hall") return BuildingKind::Hall;
  if (k == "ruins") return BuildingKind::Ruins;
  if (k == "spires") return BuildingKind::Spires;
  if (k == "shrine_gate") return BuildingKind::ShrineGate;
  if (k == "harbour_town") return BuildingKind::HarbourTown;
  if (k == "temple") return BuildingKind::Temple;
  if (k == "citadel") return BuildingKind::Citadel;
  if (k == "villa") return BuildingKind::Villa;
  return BuildingKind::Unknown;
}

std::string building_kind_id(BuildingKind k) {
  switch (k) {
    case BuildingKind::Academy: return "academy";
    case BuildingKind::Courtyard: return "courtyard";
    case BuildingKind::Salon: return "salon";
    case BuildingKind::Gallery: return "gallery";
    case BuildingKind::Compound: return "compound";
    case BuildingKind::Hall: return "hall";
    case BuildingKind::Ruins: return "ruins";
    case BuildingKind::Spires: return "spires";
    case BuildingKind::ShrineGate: return "shrine_gate";
    case BuildingKind::HarbourTown: return "harbour_town";
    case BuildingKind::Temple: return "temple";
    case BuildingKind::Citadel: return "citadel";
    case BuildingKind::Villa: return "villa";
    case BuildingKind::Unknown: return "unknown";
  }
  return "unknown";
}

std::string building_kind_label(BuildingKind k) {
  switch (k) {
    case BuildingKind::Academy: return "Academy";
    case BuildingKind::Courtyard: return "Courtyard";
    case BuildingKind::Salon: return "Velvet Salon";
    case BuildingKind::Gallery: return "Gallery Hall";
    case BuildingKind::Compound: return "Compound";
    case BuildingKind::Hall: return "Sparring Hall";
    case BuildingKind::Ruins: return "Ruined Capital";
    case BuildingKind::Spires: return "Gothic Spires";
    case BuildingKind::ShrineGate: return "Shrine Gate";
    case BuildingKind::HarbourTown: return "Harbour Town";
    case BuildingKind::Temple: return "Temple";
    case BuildingKind::Citadel: return "Citadel";
    case BuildingKind::Villa: return "Villa";
    case BuildingKind::Unknown: return "Unknown (?)";
  }
  return "Unknown (?)";
}

bool MapBuilding::is_undecided() const {
  return placement_confidence != PlacementConfidence::Overseer ||
         coord_confidence != CoordConfidence::OverseerReviewed;
}

bool MapBuilding::matches_query(std::string_view query_lower) const {
  if (query_lower.empty()) return true;
  auto contains = [&](const std::string& hay) {
    return to_lower_ascii(hay).find(query_lower) != std::string::npos;
  };
  return contains(id) || contains(region_id) || contains(title) || contains(source) ||
         (kind != BuildingKind::Unknown &&
          (contains(building_kind_id(kind)) || contains(building_kind_label(kind))));
}

bool MapPin::has_untyped_character_link() const {
  for (const auto& c : characters) {
    if (c.role.empty() || to_lower_ascii(c.confidence) == "untyped") return true;
  }
  return false;
}

bool MapPin::is_undecided() const {
  if (placement_confidence != PlacementConfidence::Overseer) return true;
  if (coord_confidence != CoordConfidence::OverseerReviewed) return true;
  for (const auto& c : characters) {
    const std::string conf = to_lower_ascii(c.confidence);
    if (c.role.empty() || conf == "untyped" || conf == "inferred" || conf == "open") {
      return true;
    }
  }
  return false;
}

bool MapPin::matches_query(std::string_view query_lower) const {
  if (query_lower.empty()) return true;
  auto contains = [&](const std::string& hay) {
    return to_lower_ascii(hay).find(query_lower) != std::string::npos;
  };
  if (contains(id) || contains(title) || contains(description) || contains(source)) return true;
  for (const auto& a : aliases) {
    if (contains(a)) return true;
  }
  for (const auto& c : characters) {
    if (contains(c.id) || contains(c.role)) return true;
  }
  for (const auto& b : buildings) {
    if (b.matches_query(query_lower)) return true;
  }
  return false;
}

const MapPin* AtlasMapModel::find_pin(std::string_view id) const {
  for (const auto& p : pins) {
    if (p.id == id || p.region_id == id) return &p;
  }
  return nullptr;
}

const MapCharacterInfo* AtlasMapModel::find_character(std::string_view id) const {
  const std::string key = to_lower_ascii(trim_ascii(id));
  auto it = characters.find(key);
  if (it != characters.end()) return &it->second;
  return nullptr;
}

const MapBuilding* AtlasMapModel::find_building(std::string_view region_id,
                                                std::string_view building_id) const {
  const MapPin* pin = find_pin(region_id);
  if (!pin) return nullptr;
  for (const auto& b : pin->buildings) {
    if (b.id == building_id) return &b;
  }
  return nullptr;
}

std::vector<const MapBuilding*> AtlasMapModel::all_buildings() const {
  std::vector<const MapBuilding*> out;
  for (const auto& p : pins) {
    for (const auto& b : p.buildings) {
      out.push_back(&b);
    }
  }
  return out;
}

std::vector<std::string> AtlasMapModel::pin_ids_for_character(
    std::string_view character_id) const {
  const std::string target = to_lower_ascii(character_id);
  std::vector<std::string> res;
  for (const auto& p : pins) {
    for (const auto& c : p.characters) {
      if (to_lower_ascii(c.id) == target) {
        res.push_back(p.id);
        break;
      }
    }
  }
  return res;
}

bool parse_lore_index_json(const std::string& json_text, AtlasMapModel& out,
                           std::string* error_out) {
  JsonVal root;
  JsonParser parser(json_text);
  if (!parser.parse(root, error_out)) return false;
  if (!root.is_object()) {
    if (error_out) *error_out = "lore index root is not a JSON object";
    return false;
  }
  const JsonVal* plate = root.get("plate");
  const JsonVal* regions = root.get("regions");
  if (!plate || !plate->is_object() || !regions || !regions->is_array()) {
    if (error_out) *error_out = "lore index missing required 'plate' object or 'regions' array";
    return false;
  }

  AtlasMapModel model;
  model.index_version = root.int_or("index_version", 0);
  model.plate.asset_id = plate->str_or("asset_id");
  model.plate.path = plate->str_or("path");
  model.plate.sha256 = to_lower_ascii(plate->str_or("sha256"));
  parse_size_pair(plate->get("size"), model.plate.width, model.plate.height);

  int idx = 0;
  for (const JsonVal& r : *regions->as_array()) {
    if (!r.is_object()) continue;
    MapPin p = parse_region_entry(r, 100 - idx);
    if (!p.id.empty()) {
      model.pins.push_back(std::move(p));
      ++idx;
    }
  }

  if (const JsonVal* chars = root.get("characters"); chars && chars->is_array()) {
    for (const JsonVal& c : *chars->as_array()) {
      if (!c.is_object()) continue;
      MapCharacterInfo info = parse_character_entry(c);
      if (!info.id.empty()) {
        model.characters[to_lower_ascii(info.id)] = std::move(info);
      }
    }
  }

  out = std::move(model);
  return true;
}

bool parse_world_map_json(const std::string& json_text, AtlasMapModel& out,
                          std::string* error_out) {
  JsonVal root;
  JsonParser parser(json_text);
  if (!parser.parse(root, error_out)) return false;
  if (!root.is_object()) {
    if (error_out) *error_out = "world_map root is not a JSON object";
    return false;
  }
  const JsonVal* cont = root.get("continent");
  if (!cont || !cont->is_object()) {
    if (error_out) *error_out = "world_map missing 'continent' object";
    return false;
  }
  const JsonVal* regions = cont->get("regions");
  if (!regions || !regions->is_array()) {
    if (error_out) *error_out = "world_map missing 'continent.regions' array";
    return false;
  }

  AtlasMapModel model;
  model.index_version = root.int_or("schema_version", 1);
  model.plate.asset_id = cont->str_or("plate_asset_id");
  model.plate.path = cont->str_or("plate_path");
  model.plate.sha256 = to_lower_ascii(cont->str_or("plate_sha256"));
  parse_size_pair(cont->get("plate_size"), model.plate.width, model.plate.height);

  struct PinMeta {
    ZoomBand zoom_band = ZoomBand::World;
    int priority = 50;
    std::string title;
  };
  std::map<std::string, PinMeta> meta_by_region;
  if (const JsonVal* pins_arr = root.get("pins"); pins_arr && pins_arr->is_array()) {
    for (const JsonVal& pm : *pins_arr->as_array()) {
      if (!pm.is_object()) continue;
      const std::string rid = pm.str_or("region_id", pm.str_or("id"));
      if (rid.empty()) continue;
      PinMeta m;
      m.zoom_band = parse_zoom_band(pm.str_or("zoom_band", "world"));
      m.priority = pm.int_or("priority", 50);
      m.title = pm.str_or("title");
      meta_by_region[rid] = std::move(m);
    }
  }

  int idx = 0;
  for (const JsonVal& r : *regions->as_array()) {
    if (!r.is_object()) continue;
    MapPin p = parse_region_entry(r, 100 - idx);
    if (p.id.empty()) continue;
    if (auto it = meta_by_region.find(p.region_id); it != meta_by_region.end()) {
      p.zoom_band = it->second.zoom_band;
      p.priority = it->second.priority;
      if (!it->second.title.empty()) p.title = it->second.title;
    }
    model.pins.push_back(std::move(p));
    ++idx;
  }

  out = std::move(model);
  return true;
}

bool parse_atlas_json(const std::string& json_text, AtlasMapModel& out, std::string* error_out) {
  JsonVal root;
  JsonParser parser(json_text);
  if (!parser.parse(root, error_out)) return false;
  if (!root.is_object()) {
    if (error_out) *error_out = "atlas JSON root is not an object";
    return false;
  }
  if (root.get("plate") && root.get("regions")) {
    return parse_lore_index_json(json_text, out, error_out);
  }
  if (root.get("continent")) {
    return parse_world_map_json(json_text, out, error_out);
  }
  if (error_out) {
    *error_out = "unrecognized atlas JSON shape (expected /lore/index or world_map.json)";
  }
  return false;
}

}  // namespace rp::dashboard::atlas
