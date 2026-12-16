// Local glTF/GLB validation, header probe and per-region model discovery.
#include "screens/atlas/buildings/atlas_building_model.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <set>
#include <sstream>
#include <utility>

#include "screens/atlas/buildings/atlas_building_model_detail.hpp"
#include "screens/atlas/common/atlas_json.hpp"

namespace rp::dashboard::atlas_buildings {

namespace {

using namespace detail_building_model;

using rp::dashboard::atlas_json::JsonParser;
using rp::dashboard::atlas_json::JsonValue;

uint32_t read_u32_le(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

bool is_gltf_extension(const std::filesystem::path& p) {
  const std::string ext = to_lower(p.extension().string());
  return ext == ".glb" || ext == ".gltf";
}

bool path_within_root(const std::filesystem::path& candidate, const std::filesystem::path& root) {
  if (root.empty()) return true;
  std::error_code ec;
  const auto c_root = std::filesystem::weakly_canonical(root, ec);
  const auto c_cand = std::filesystem::weakly_canonical(candidate, ec);
  if (ec) return false;
  const std::string rs = c_root.string();
  const std::string cs = c_cand.string();
  if (cs == rs) return true;
  return cs.size() > rs.size() && cs.compare(0, rs.size(), rs) == 0 &&
         cs[rs.size()] == std::filesystem::path::preferred_separator;
}

void extract_gltf_counts(const JsonValue& root, GlbProbeResult& out) {
  if (const auto* asset = root.get("asset"); asset && asset->is_object()) {
    const std::string ver = asset->str_or("version");
    if (!ver.empty() && std::isdigit(static_cast<unsigned char>(ver[0]))) {
      out.gltf_major_version = ver[0] - '0';
    }
  }
  const auto* accessors = root.get("accessors");
  const auto* meshes = root.get("meshes");
  if (!meshes || !meshes->is_array()) return;
  out.mesh_count = static_cast<int>(meshes->as_array()->size());

  int tris = 0;
  for (const auto& mesh : *meshes->as_array()) {
    const auto* prims = mesh.get("primitives");
    if (!prims || !prims->is_array()) continue;
    for (const auto& prim : *prims->as_array()) {
      int acc_idx = -1;
      if (const auto* idx_val = prim.get("indices"); idx_val && idx_val->is_number()) {
        acc_idx = idx_val->as_int(-1);
      } else if (const auto* attrs = prim.get("attributes"); attrs && attrs->is_object()) {
        if (const auto* pos = attrs->get("POSITION"); pos && pos->is_number()) {
          acc_idx = pos->as_int(-1);
        }
      }
      if (acc_idx >= 0 && accessors && accessors->is_array() &&
          static_cast<std::size_t>(acc_idx) < accessors->as_array()->size()) {
        const int count = (*accessors->as_array())[static_cast<std::size_t>(acc_idx)].int_or("count", 0);
        tris += count / 3;
      }
    }
  }
  out.triangle_count = tris;
}

}  // namespace

bool validate_local_gltf_path(const std::filesystem::path& path,
                              const std::filesystem::path& allowed_root,
                              std::string* error_out) {
  const std::string raw = path.string();
  if (raw.empty()) {
    if (error_out) *error_out = "empty model path";
    return false;
  }
  const std::string low = to_lower(raw);
  if (low.rfind("http://", 0) == 0 || low.rfind("https://", 0) == 0 ||
      low.rfind("ftp://", 0) == 0) {
    if (error_out) *error_out = "remote URLs are disallowed; local glTF/GLB files only";
    return false;
  }
  for (const auto& part : path) {
    if (part == "..") {
      if (error_out) *error_out = "parent-directory traversal disallowed";
      return false;
    }
  }
  if (!is_gltf_extension(path)) {
    if (error_out) *error_out = "file extension must be .glb or .gltf";
    return false;
  }
  if (!allowed_root.empty() && !path_within_root(path, allowed_root)) {
    if (error_out) *error_out = "model path escapes allowed root directory";
    return false;
  }
  std::error_code ec;
  if (!std::filesystem::is_regular_file(path, ec)) {
    if (error_out) *error_out = "local model file does not exist";
    return false;
  }
  return true;
}

GlbProbeResult probe_gltf_file(const std::filesystem::path& path) {
  GlbProbeResult res;
  std::string val_err;
  if (!validate_local_gltf_path(path, {}, &val_err)) {
    res.error = val_err;
    return res;
  }
  std::error_code ec;
  res.file_size_bytes = static_cast<std::uint64_t>(std::filesystem::file_size(path, ec));
  if (ec || res.file_size_bytes < 12) {
    res.error = "model file is empty or truncated";
    return res;
  }

  std::ifstream in(path, std::ios::binary);
  if (!in.is_open()) {
    res.error = "unable to open local model file";
    return res;
  }

  const std::string ext = to_lower(path.extension().string());
  if (ext == ".glb") {
    uint8_t hdr[20] = {};
    in.read(reinterpret_cast<char*>(hdr), sizeof(hdr));
    if (in.gcount() < 20) {
      res.error = "truncated GLB header";
      return res;
    }
    const uint32_t magic = read_u32_le(hdr);
    const uint32_t version = read_u32_le(hdr + 4);
    const uint32_t total_len = read_u32_le(hdr + 8);
    const uint32_t chunk0_len = read_u32_le(hdr + 12);
    const uint32_t chunk0_type = read_u32_le(hdr + 16);
    if (magic != 0x46546C67u) {  // "glTF"
      res.error = "invalid GLB magic header";
      return res;
    }
    if (version != 2u) {
      res.error = "unsupported glTF binary version (expected 2)";
      return res;
    }
    if (total_len > res.file_size_bytes || chunk0_type != 0x4E4F534Au ||
        chunk0_len > res.file_size_bytes - 20) {
      res.error = "corrupt GLB JSON chunk";
      return res;
    }
    std::string json_chunk(chunk0_len, '\0');
    in.read(json_chunk.data(), static_cast<std::streamsize>(chunk0_len));
    if (static_cast<uint32_t>(in.gcount()) != chunk0_len) {
      res.error = "truncated GLB JSON chunk";
      return res;
    }
    JsonValue root;
    std::string perr;
    if (!JsonParser(json_chunk).parse(root, &perr) || !root.is_object()) {
      res.error = "invalid GLB embedded JSON: " + perr;
      return res;
    }
    res.is_binary_glb = true;
    res.gltf_major_version = 2;
    extract_gltf_counts(root, res);
    res.ok = true;
    return res;
  }

  // Plain .gltf JSON file (cap read to 16 MB for safety).
  if (res.file_size_bytes > 16u * 1024u * 1024u) {
    res.error = ".gltf JSON exceeds 16 MB limit";
    return res;
  }
  std::ostringstream ss;
  ss << in.rdbuf();
  JsonValue root;
  std::string perr;
  if (!JsonParser(ss.str()).parse(root, &perr) || !root.is_object()) {
    res.error = "invalid .gltf JSON: " + perr;
    return res;
  }
  extract_gltf_counts(root, res);
  if (res.gltf_major_version != 2) {
    res.error = "unsupported .gltf asset.version (expected 2.x)";
    return res;
  }
  res.ok = true;
  return res;
}

RegionBuildingsCatalog discover_region_buildings(
    std::string_view region_id, std::string_view region_title,
    std::string_view placement_confidence, std::string_view coord_confidence,
    const std::filesystem::path& data_root, const std::filesystem::path& repo_root,
    const std::filesystem::path& override_root) {
  RegionBuildingsCatalog cat;
  cat.region_id = sanitize_slug(region_id);
  cat.region_title = region_title.empty() ? humanize_slug(cat.region_id) : std::string(region_title);
  cat.placement_confidence = std::string(placement_confidence);
  cat.coord_confidence = std::string(coord_confidence);
  cat.expected_dir_hint =
      "$ROGUE_PLAY_DATA/atlas/models/" + (cat.region_id.empty() ? "<region>" : cat.region_id) + "/";
  if (cat.region_id.empty()) return cat;

  std::set<std::string> seen_ids;
  std::set<std::string> seen_files;

  auto scan_dir = [&](const std::filesystem::path& dir, ProvenanceKind prov,
                      const std::string& display_prefix) {
    std::error_code ec;
    if (dir.empty() || !std::filesystem::is_directory(dir, ec)) return;

    // 1. Optional region manifest (`buildings.json` or `manifest.json`) supporting both
    //    linked `.glb`/`.gltf` files and planned-but-pending buildings ("No glTF Yet").
    for (const char* mname : {"buildings.json", "manifest.json"}) {
      const auto mpath = dir / mname;
      if (!std::filesystem::is_regular_file(mpath, ec)) continue;
      std::ifstream in(mpath);
      if (!in.is_open()) continue;
      std::ostringstream ss;
      ss << in.rdbuf();
      JsonValue root;
      std::string err;
      if (!JsonParser(ss.str()).parse(root, &err) || !root.is_object()) continue;
      const auto* arr = root.get("buildings");
      if (!arr || !arr->is_array()) continue;
      for (const auto& item : *arr->as_array()) {
        if (!item.is_object()) continue;
        BuildingEntry entry;
        entry.region_id = cat.region_id;
        entry.id = sanitize_slug(item.str_or("id"));
        entry.title = item.str_or("title");
        entry.provenance = prov;
        entry.placement_confidence = item.str_or("placement_confidence");
        entry.coord_confidence = item.str_or("coord_confidence");
        entry.source = item.str_or("source");
        entry.status_note = item.str_or("status");
        const std::string rel_file = item.str_or("file");
        if (entry.id.empty() && !rel_file.empty()) {
          entry.id = sanitize_slug(std::filesystem::path(rel_file).stem().string());
        }
        if (entry.id.empty() || is_lod_or_kit_stem(entry.id)) continue;
        if (entry.title.empty()) entry.title = humanize_slug(entry.id);

        if (!rel_file.empty()) {
          const auto candidate = dir / std::filesystem::path(rel_file).filename();
          std::string verr;
          if (validate_local_gltf_path(candidate, dir, &verr)) {
            const auto probe = probe_gltf_file(candidate);
            if (probe.ok) {
              entry.file_path = candidate;
              entry.display_path = display_prefix + candidate.filename().string();
              entry.has_model = true;
              entry.file_size_bytes = probe.file_size_bytes;
              entry.triangle_count = probe.triangle_count;
              if (entry.status_note.empty()) {
                entry.status_note = probe.is_binary_glb ? "Local glTF binary" : "Local glTF scene";
              }
              seen_files.insert(candidate.filename().string());
            } else {
              entry.status_note = "Invalid model: " + probe.error;
            }
          } else if (entry.status_note.empty()) {
            entry.status_note = "Model file pending (" + rel_file + ")";
          }
        } else if (entry.status_note.empty()) {
          entry.status_note = "No glTF model linked yet";
        }

        if (seen_ids.insert(entry.id).second) {
          cat.buildings.push_back(std::move(entry));
        }
      }
      break;
    }

    // 2. Discover any `.glb` or `.gltf` files placed directly in the region folder.
    std::vector<std::filesystem::path> files;
    for (const auto& de : std::filesystem::directory_iterator(dir, ec)) {
      if (ec) break;
      if (!de.is_regular_file(ec)) continue;
      if (is_gltf_extension(de.path())) files.push_back(de.path());
    }
    std::sort(files.begin(), files.end());
    // Also the per-building folder layout `<id>/<id>.glb` (how staged Blender output under
    // temp/renders/models/atlas/ is laid out, with LODs and stats.json in that folder).
    // Flat files sort first, so a flat `<id>.glb` beats a nested one in the same root.
    std::vector<std::filesystem::path> nested;
    for (const auto& de : std::filesystem::directory_iterator(dir, ec)) {
      if (ec) break;
      if (!de.is_directory(ec)) continue;
      const std::string sub = de.path().filename().string();
      for (const char* ext : {".glb", ".gltf"}) {
        const auto cand = de.path() / (sub + ext);
        if (std::filesystem::is_regular_file(cand, ec)) {
          nested.push_back(cand);
          break;
        }
      }
    }
    std::sort(nested.begin(), nested.end());
    files.insert(files.end(), nested.begin(), nested.end());

    for (const auto& f : files) {
      const std::string fname = f.filename().string();
      if (seen_files.count(fname) != 0) continue;
      const auto probe = probe_gltf_file(f);
      if (!probe.ok) continue;

      BuildingEntry entry;
      entry.region_id = cat.region_id;
      entry.id = sanitize_slug(f.stem().string());
      if (entry.id.empty() || is_lod_or_kit_stem(entry.id) || !seen_ids.insert(entry.id).second) {
        continue;
      }
      entry.title = humanize_slug(f.stem().string());
      entry.file_path = f;
      entry.display_path = display_prefix + (f.parent_path() == dir
                                                 ? fname
                                                 : f.parent_path().filename().string() + "/" + fname);
      entry.provenance = prov;
      entry.has_model = true;
      entry.file_size_bytes = probe.file_size_bytes;
      entry.triangle_count = probe.triangle_count;
      entry.status_note = probe.is_binary_glb ? "Local glTF binary" : "Local glTF scene";
      seen_files.insert(fname);
      cat.buildings.push_back(std::move(entry));
    }
  };

  // Precedence: dev override, then repo-cleared, then the nc_internal_only data dir.
  // `seen_ids` keeps the first folder's entry for an id.
  if (!override_root.empty()) {
    scan_dir(override_root / cat.region_id, ProvenanceKind::StagedPreview,
             std::string("$") + kModelsOverrideEnv + "/" + cat.region_id + "/");
  }
  if (!repo_root.empty()) {
    scan_dir(repo_root / "game" / "art" / "models" / "atlas" / cat.region_id,
             ProvenanceKind::RepoCleared, "game/art/models/atlas/" + cat.region_id + "/");
  }
  if (!data_root.empty()) {
    scan_dir(data_root / "atlas" / "models" / cat.region_id, ProvenanceKind::NcInternalOnly,
             "$ROGUE_PLAY_DATA/atlas/models/" + cat.region_id + "/");
  }
  if (!repo_root.empty()) {

    // Merge optional spatial/confidence metadata from `game/data/world_map/world_map.json`
    // (U8a #283). Enriches existing disk models and surfaces declared pending buildings.
    std::vector<BuildingEntry> wm_buildings;
    std::string wm_title = region_title.empty() ? std::string() : std::string(region_title);
    std::string wm_pconf = cat.placement_confidence;
    std::string wm_cconf = cat.coord_confidence;
    if (load_world_map_buildings(repo_root / "game" / "data" / "world_map" / "world_map.json",
                                 cat.region_id, wm_buildings, &wm_title, &wm_pconf, &wm_cconf)) {
      if (region_title.empty() && !wm_title.empty()) cat.region_title = wm_title;
      if (cat.placement_confidence.empty() && !wm_pconf.empty()) {
        cat.placement_confidence = wm_pconf;
      }
      if (cat.coord_confidence.empty() && !wm_cconf.empty()) {
        cat.coord_confidence = wm_cconf;
      }
      for (const auto& wb : wm_buildings) {
        const int idx = find_building_index(cat, wb.id);
        if (idx >= 0) {
          auto& dst = cat.buildings[static_cast<std::size_t>(idx)];
          if (!wb.title.empty() && (dst.title.empty() || dst.title == humanize_slug(dst.id))) {
            dst.title = wb.title;
          }
          if (dst.placement_confidence.empty()) dst.placement_confidence = wb.placement_confidence;
          if (dst.coord_confidence.empty()) dst.coord_confidence = wb.coord_confidence;
          if (dst.source.empty()) dst.source = wb.source;
          if (dst.kind.empty()) dst.kind = wb.kind;
          if (wb.has_world_uv) {
            dst.world_u = wb.world_u;
            dst.world_v = wb.world_v;
            dst.has_world_uv = true;
          }
        } else {
          cat.buildings.push_back(wb);
        }
      }
    }
  }

  return cat;
}

}  // namespace rp::dashboard::atlas_buildings
