#include "screens/atlas/shell/atlas_index_model_detail.hpp"

namespace rp::dashboard::atlas_shell {

using namespace detail_atlas_index_model;

namespace {

SourceRef parse_source_value(const JsonValue* val) {
  if (!val || val->is_null()) return {};
  if (val->is_string()) return parse_source_string(val->as_string());
  if (val->is_object()) {
    SourceRef ref;
    if (const auto* f = val->get("file")) ref.file = f->as_string();
    if (const auto* a = val->get("anchor")) ref.anchor = a->as_string();
    if (const auto* q = val->get("quote")) ref.quote = q->as_string();
    if (const auto* l = val->get("line"); l && l->is_number()) ref.line = l->as_int(0);
    if (const auto* t = val->get("text")) ref.raw_text = t->as_string();
    return ref;
  }
  return {};
}

std::vector<std::string> parse_string_list(const JsonValue* val) {
  std::vector<std::string> out;
  if (!val || !val->is_array()) return out;
  for (const auto& item : *val->as_array()) {
    if (item.is_string()) out.push_back(item.as_string());
  }
  return out;
}

AtlasRegion parse_region_obj(const JsonValue& item) {
  AtlasRegion r;
  if (const auto* v = item.get("id")) r.id = v->as_string();
  if (const auto* v = item.get("title")) r.title = v->as_string();
  if (r.title.empty()) {
    if (const auto* v = item.get("name")) r.title = v->as_string();
  }
  if (r.title.empty()) r.title = r.id;
  if (const auto* v = item.get("description")) r.description = v->as_string();
  if (r.description.empty()) {
    if (const auto* v = item.get("blurb")) r.description = v->as_string();
  }
  if (const auto* uv = item.get("world_uv"); uv && uv->is_array() && uv->as_array()->size() >= 2) {
    const auto& a = *uv->as_array();
    if (a[0].is_number() && a[1].is_number()) {
      r.world_u = a[0].as_double();
      r.world_v = a[1].as_double();
      r.has_uv = true;
    }
  } else if (const auto* u = item.get("u"); u && u->is_number()) {
    if (const auto* v = item.get("v"); v && v->is_number()) {
      r.world_u = u->as_double();
      r.world_v = v->as_double();
      r.has_uv = true;
    }
  }
  if (const auto* v = item.get("placement_confidence")) r.placement_confidence = v->as_string();
  if (r.placement_confidence.empty()) {
    if (const auto* v = item.get("confidence")) r.placement_confidence = v->as_string();
  }
  if (const auto* v = item.get("coord_confidence")) r.coord_confidence = v->as_string();
  r.source = parse_source_value(item.get("source"));
  r.aliases = parse_string_list(item.get("aliases"));

  if (const auto* chars = item.get("characters"); chars && chars->is_array()) {
    for (const auto& c : *chars->as_array()) {
      RegionCharacterLink link;
      if (c.is_string()) {
        link.character_id = c.as_string();
      } else if (c.is_object()) {
        if (const auto* cid = c.get("id")) link.character_id = cid->as_string();
        if (link.character_id.empty()) {
          if (const auto* cid = c.get("character_id")) link.character_id = cid->as_string();
        }
        if (const auto* role = c.get("role")) link.role = role->as_string();
        if (const auto* conf = c.get("confidence")) link.confidence = conf->as_string();
        link.source = parse_source_value(c.get("source"));
      }
      if (!link.character_id.empty()) r.characters.push_back(std::move(link));
    }
  }

  if (const auto* blds = item.get("buildings"); blds && blds->is_array()) {
    for (const auto& bv : *blds->as_array()) {
      if (!bv.is_object()) continue;
      AtlasBuilding b;
      if (const auto* v = bv.get("id")) b.id = v->as_string();
      if (const auto* v = bv.get("title")) b.title = v->as_string();
      if (b.title.empty()) b.title = b.id;
      if (const auto* v = bv.get("kind")) b.kind = v->as_string();
      if (const auto* uv = bv.get("world_uv"); uv && uv->is_array() && uv->as_array()->size() >= 2) {
        const auto& a = *uv->as_array();
        if (a[0].is_number() && a[1].is_number()) {
          b.world_u = a[0].as_double();
          b.world_v = a[1].as_double();
          b.has_uv = true;
        }
      }
      if (const auto* v = bv.get("placement_confidence")) b.placement_confidence = v->as_string();
      if (const auto* v = bv.get("coord_confidence")) b.coord_confidence = v->as_string();
      b.source = parse_source_value(bv.get("source"));
      if (!b.id.empty()) r.buildings.push_back(std::move(b));
    }
  }
  return r;
}

}  // namespace

SourceRef parse_source_string(std::string_view raw) {
  SourceRef ref;
  ref.raw_text = trim(raw);
  if (ref.raw_text.empty()) return ref;

  // Check if the string begins with a repo-relative markdown/json path like
  // "docs/design/characters/boss_1_brief.md (stage-1 boss...)" or
  // "docs/design/bibles/lore_bible.md §4.2".
  size_t end = 0;
  while (end < ref.raw_text.size()) {
    const unsigned char c = static_cast<unsigned char>(ref.raw_text[end]);
    if (std::isspace(c) || c == '(' || c == ')' || c == ',' || c == ';') break;
    ++end;
  }
  const std::string_view head(ref.raw_text.data(), end);
  if (head.find('/') != std::string_view::npos &&
      (head.size() >= 3 && (head.substr(head.size() - 3) == ".md" ||
                            (head.size() >= 5 && head.substr(head.size() - 5) == ".json")))) {
    // Strip optional #anchor suffix from head.
    const size_t hash = head.find('#');
    if (hash != std::string_view::npos) {
      ref.file = std::string(head.substr(0, hash));
      ref.anchor = std::string(head.substr(hash));
    } else {
      ref.file = std::string(head);
    }
  }
  return ref;
}

bool parse_lore_index_json(std::string_view json_text, AtlasIndex& out, std::string* error_out) {
  JsonValue root;
  JsonParser parser(json_text);
  if (!parser.parse(root, error_out)) return false;
  if (!root.is_object()) {
    if (error_out) *error_out = "lore index JSON root must be an object";
    return false;
  }

  AtlasIndex parsed;
  parsed.raw_json = std::string(json_text);

  if (const auto* iv = root.get("index_version")) {
    parsed.index_version = iv->as_int(0);
  }

  // Plate block: /lore/index uses "plate"; world_map.json may use "base_map" or "plate".
  if (const auto* plate = root.get("plate"); plate && plate->is_object()) {
    if (const auto* v = plate->get("asset_id")) parsed.plate.asset_id = v->as_string();
    if (const auto* v = plate->get("path")) parsed.plate.path = v->as_string();
    if (const auto* v = plate->get("sha256")) parsed.plate.sha256 = v->as_string();
    if (const auto* sz = plate->get("size"); sz && sz->is_array() && sz->as_array()->size() >= 2) {
      parsed.plate.width = (*sz->as_array())[0].as_int(0);
      parsed.plate.height = (*sz->as_array())[1].as_int(0);
    }
  } else if (const auto* bm = root.get("base_map"); bm && bm->is_object()) {
    if (const auto* v = bm->get("path")) parsed.plate.path = v->as_string();
    if (const auto* v = bm->get("sha256")) parsed.plate.sha256 = v->as_string();
    if (const auto* v = bm->get("width")) parsed.plate.width = v->as_int(0);
    if (const auto* v = bm->get("height")) parsed.plate.height = v->as_int(0);
  }

  // Regions (or fallback world_map.json "pins").
  const JsonValue* regions_val = root.get("regions");
  if (!regions_val) regions_val = root.get("pins");
  if (regions_val && regions_val->is_array()) {
    for (const auto& item : *regions_val->as_array()) {
      if (!item.is_object()) continue;
      AtlasRegion r = parse_region_obj(item);
      if (!r.id.empty()) parsed.regions.push_back(std::move(r));
    }
  }

  // Characters.
  if (const auto* chars = root.get("characters"); chars && chars->is_array()) {
    for (const auto& item : *chars->as_array()) {
      if (!item.is_object()) continue;
      AtlasCharacter c;
      if (const auto* v = item.get("id")) c.id = v->as_string();
      if (const auto* v = item.get("name")) c.name = v->as_string();
      if (c.name.empty()) c.name = c.id;
      if (const auto* v = item.get("kind")) c.kind = v->as_string();
      if (const auto* v = item.get("squad"); v && v->is_number()) c.squad = v->as_int(0);
      if (const auto* v = item.get("confidence")) c.confidence = v->as_string();
      c.aliases = parse_string_list(item.get("aliases"));
      c.brief = parse_source_value(item.get("brief"));
      c.lore = parse_source_value(item.get("lore"));
      c.squad_source = parse_source_value(item.get("squad_source"));
      if (const auto* p = item.get("portrait"); p && p->is_object()) {
        if (const auto* av = p->get("available"); av && av->is_bool()) {
          c.portrait.available = std::get<bool>(av->data);
        }
        if (const auto* v = p->get("path")) c.portrait.path = v->as_string();
        if (const auto* v = p->get("tier")) c.portrait.tier = v->as_string();
        if (const auto* v = p->get("url_full")) c.portrait.url_full = v->as_string();
        if (const auto* v = p->get("url_thumb")) c.portrait.url_thumb = v->as_string();
        c.portrait.source = parse_source_value(p->get("source"));
      }
      if (const auto* links = item.get("links"); links && links->is_array()) {
        for (const auto& lv : *links->as_array()) {
          if (!lv.is_object()) continue;
          CharacterRegionLink l;
          if (const auto* v = lv.get("region_id")) l.region_id = v->as_string();
          if (const auto* v = lv.get("role")) l.role = v->as_string();
          if (const auto* v = lv.get("confidence")) l.confidence = v->as_string();
          l.source = parse_source_value(lv.get("source"));
          if (!l.region_id.empty()) c.links.push_back(std::move(l));
        }
      }
      if (!c.id.empty()) parsed.characters.push_back(std::move(c));
    }
  }

  // Factions.
  if (const auto* facs = root.get("factions"); facs && facs->is_array()) {
    for (const auto& item : *facs->as_array()) {
      if (!item.is_object()) continue;
      AtlasFaction f;
      if (const auto* v = item.get("id")) f.id = v->as_string();
      if (const auto* v = item.get("name")) f.name = v->as_string();
      if (f.name.empty()) f.name = f.id;
      if (const auto* v = item.get("confidence")) f.confidence = v->as_string();
      f.members = parse_string_list(item.get("members"));
      f.source = parse_source_value(item.get("source"));
      if (!f.id.empty()) parsed.factions.push_back(std::move(f));
    }
  }

  // Retired fiction names (#305, #320): kept strictly separate from live aliases.
  if (const auto* rets = root.get("retired_names"); rets && rets->is_array()) {
    for (const auto& item : *rets->as_array()) {
      if (!item.is_object()) continue;
      AtlasRetiredName r;
      if (const auto* v = item.get("name")) r.name = v->as_string();
      if (const auto* v = item.get("former_of")) r.former_of = v->as_string();
      r.source = parse_source_value(item.get("source"));
      if (!r.name.empty()) parsed.retired_names.push_back(std::move(r));
    }
  }

  // Relationship graph (§7).
  if (const auto* g = root.get("graph"); g && g->is_object()) {
    if (const auto* v = g->get("source_anchor")) parsed.graph_source_anchor = v->as_string();
    if (const auto* nodes = g->get("nodes"); nodes && nodes->is_array()) {
      for (const auto& nv : *nodes->as_array()) {
        if (!nv.is_object()) continue;
        AtlasGraphNode n;
        if (const auto* v = nv.get("id")) n.id = v->as_string();
        if (const auto* v = nv.get("display")) n.display = v->as_string();
        if (n.display.empty()) n.display = n.id;
        if (const auto* v = nv.get("mermaid_id")) n.mermaid_id = v->as_string();
        if (const auto* v = nv.get("kind")) n.kind = v->as_string();
        if (const auto* v = nv.get("subgraph")) n.subgraph = v->as_string();
        if (const auto* v = nv.get("line"); v && v->is_number()) n.line = v->as_int(0);
        if (!n.id.empty()) parsed.graph_nodes.push_back(std::move(n));
      }
    }
    if (const auto* edges = g->get("edges"); edges && edges->is_array()) {
      for (const auto& ev : *edges->as_array()) {
        if (!ev.is_object()) continue;
        AtlasGraphEdge e;
        if (const auto* v = ev.get("id")) e.id = v->as_string();
        if (const auto* v = ev.get("key")) e.key = v->as_string();
        if (const auto* v = ev.get("from")) e.from = v->as_string();
        if (const auto* v = ev.get("to")) e.to = v->as_string();
        if (const auto* v = ev.get("label")) e.label = v->as_string();
        if (const auto* v = ev.get("style")) e.style = v->as_string();
        e.source = parse_source_value(ev.get("source"));
        if (!e.from.empty() || !e.to.empty()) parsed.graph_edges.push_back(std::move(e));
      }
    }
    if (const auto* subs = g->get("subgraphs"); subs && subs->is_array()) {
      for (const auto& sv : *subs->as_array()) {
        if (!sv.is_object()) continue;
        AtlasGraphSubgraph sg;
        if (const auto* v = sv.get("id")) sg.id = v->as_string();
        if (const auto* v = sv.get("label")) sg.label = v->as_string();
        sg.members = parse_string_list(sv.get("members"));
        if (!sg.id.empty()) parsed.graph_subgraphs.push_back(std::move(sg));
      }
    }
  }

  out = std::move(parsed);
  return true;
}

const AtlasRegion* find_region(const AtlasIndex& idx, std::string_view id_or_alias) {
  if (id_or_alias.empty()) return nullptr;
  for (const auto& r : idx.regions) {
    if (r.id == id_or_alias) return &r;
  }
  const std::string needle = to_lower(trim(id_or_alias));
  for (const auto& r : idx.regions) {
    if (to_lower(r.id) == needle || to_lower(r.title) == needle) return &r;
    for (const auto& a : r.aliases) {
      if (to_lower(a) == needle) return &r;
    }
  }
  return nullptr;
}

FoundBuilding find_building(const AtlasIndex& idx, std::string_view building_id_or_title,
                            std::string_view region_id_hint) {
  if (building_id_or_title.empty()) return {};
  const std::string needle = to_lower(trim(building_id_or_title));
  const std::string region_hint = to_lower(trim(region_id_hint));
  auto match_in_region = [&](const AtlasRegion& r) -> const AtlasBuilding* {
    for (const auto& b : r.buildings) {
      if (b.id == building_id_or_title) return &b;
    }
    for (const auto& b : r.buildings) {
      if (to_lower(b.id) == needle || to_lower(b.title) == needle) return &b;
    }
    return nullptr;
  };
  if (!region_hint.empty()) {
    for (const auto& r : idx.regions) {
      if (to_lower(r.id) == region_hint) {
        if (const auto* b = match_in_region(r)) return {&r, b};
      }
    }
  }
  for (const auto& r : idx.regions) {
    if (const auto* b = match_in_region(r)) return {&r, b};
  }
  return {};
}

const AtlasCharacter* find_character(const AtlasIndex& idx, std::string_view id_or_alias) {
  if (id_or_alias.empty()) return nullptr;
  for (const auto& c : idx.characters) {
    if (c.id == id_or_alias) return &c;
  }
  const std::string needle = to_lower(trim(id_or_alias));
  for (const auto& c : idx.characters) {
    if (to_lower(c.id) == needle || to_lower(c.name) == needle) return &c;
    for (const auto& a : c.aliases) {
      if (to_lower(a) == needle) return &c;
    }
  }
  return nullptr;
}

const AtlasFaction* find_faction(const AtlasIndex& idx, std::string_view id_or_alias) {
  if (id_or_alias.empty()) return nullptr;
  const std::string needle = to_lower(trim(id_or_alias));
  for (const auto& f : idx.factions) {
    if (to_lower(f.id) == needle || to_lower(f.name) == needle) return &f;
  }
  return nullptr;
}

const AtlasGraphNode* find_graph_node(const AtlasIndex& idx, std::string_view id_or_mermaid) {
  if (id_or_mermaid.empty()) return nullptr;
  const std::string needle = to_lower(trim(id_or_mermaid));
  for (const auto& n : idx.graph_nodes) {
    if (to_lower(n.id) == needle || to_lower(n.mermaid_id) == needle ||
        to_lower(n.display) == needle) {
      return &n;
    }
  }
  return nullptr;
}

bool is_region_undecided(const AtlasRegion& region) {
  const std::string pc = to_lower(region.placement_confidence);
  const std::string cc = to_lower(region.coord_confidence);
  if (pc != "overseer" && pc != "doc") return true;
  if (cc != "overseer_reviewed") return true;
  for (const auto& link : region.characters) {
    if (link.role.empty()) return true;
    const std::string lc = to_lower(link.confidence);
    if (lc == "inferred" || lc == "open" || lc.empty()) return true;
  }
  return false;
}

bool is_character_undecided(const AtlasCharacter& ch) {
  const std::string c = to_lower(ch.confidence);
  if (c == "inferred" || c == "open" || c.empty()) return true;
  for (const auto& link : ch.links) {
    if (link.role.empty()) return true;
    const std::string lc = to_lower(link.confidence);
    if (lc == "inferred" || lc == "open" || lc.empty()) return true;
  }
  return false;
}

}  // namespace rp::dashboard::atlas_shell
