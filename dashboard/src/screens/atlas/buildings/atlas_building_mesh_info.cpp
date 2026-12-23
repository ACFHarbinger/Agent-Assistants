// LOD file discovery, stats.json reading and the per-model description.
#include "screens/atlas/buildings/atlas_building_mesh.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <locale>
#include <sstream>

#include "screens/atlas/common/atlas_json.hpp"

namespace rp::dashboard::atlas_buildings {

namespace {

using rp::dashboard::atlas_json::JsonParser;
using rp::dashboard::atlas_json::JsonValue;

std::string format_number(double v) {
  if (!std::isfinite(v)) return "?";
  std::ostringstream os;
  os.imbue(std::locale::classic());
  if (std::fabs(v - std::round(v)) < 1e-9 && std::fabs(v) < 1e15) {
    os << static_cast<long long>(std::llround(v));
    return os.str();
  }
  os << std::fixed << std::setprecision(2) << v;
  std::string s = os.str();
  while (!s.empty() && s.back() == '0') s.pop_back();
  if (!s.empty() && s.back() == '.') s.pop_back();
  return s;
}

std::string clip_text(std::string s) {
  constexpr std::size_t kMax = 120;
  if (s.size() > kMax) {
    s.resize(kMax);
    s += "…";
  }
  return s;
}

std::string format_value(const JsonValue& v) {
  if (v.is_number()) return format_number(v.as_double());
  if (v.is_bool()) return std::get<bool>(v.data) ? "yes" : "no";
  if (v.is_string()) return clip_text(v.as_string());
  if (v.is_null()) return "null";
  if (v.is_array()) {
    const auto* arr = v.as_array();
    bool all_num = !arr->empty() && arr->size() <= 4;
    for (const auto& x : *arr) all_num = all_num && x.is_number();
    if (all_num) {
      std::string s;
      for (std::size_t i = 0; i < arr->size(); ++i) {
        if (i) s += " × ";
        s += format_number((*arr)[i].as_double());
      }
      return s;
    }
    return "[" + std::to_string(arr->size()) + " items]";
  }
  if (v.is_object()) return "{" + std::to_string(v.as_object()->size()) + " keys}";
  return "?";
}

}  // namespace

std::string LodSet::summary() const {
  std::string s;
  for (int i = 0; i < 3; ++i) {
    if (!has(i)) continue;
    if (!s.empty()) s += " · ";
    s += "LOD" + std::to_string(i);
  }
  return s.empty() ? std::string("none") : s;
}

LodSet find_lod_files(const std::filesystem::path& lod0_path) {
  LodSet set;
  std::error_code ec;
  if (lod0_path.empty()) return set;
  if (std::filesystem::is_regular_file(lod0_path, ec)) set.levels[0] = lod0_path;
  const auto dir = lod0_path.parent_path();
  const std::string stem = lod0_path.stem().string();
  for (int lvl = 1; lvl <= 2; ++lvl) {
    const auto cand = dir / (stem + "_lod" + std::to_string(lvl) + ".glb");
    if (std::filesystem::is_regular_file(cand, ec)) set.levels[lvl] = cand;
  }
  return set;
}

std::array<double, 2> lod_start_distances(double radius_m, const LodDistances& d) {
  const double r = (std::isfinite(radius_m) && radius_m > 0.0) ? radius_m : 0.0;
  const double t1 = std::max(d.lod1_m, r * d.lod1_radius_mul);
  return {t1, std::max({d.lod2_m, r * d.lod2_radius_mul, t1})};
}

int desired_lod_for_distance(double distance_m, double radius_m, const LodDistances& d) {
  if (!std::isfinite(distance_m) || distance_m < 0.0) distance_m = 0.0;
  const auto starts = lod_start_distances(radius_m, d);
  if (distance_m < starts[0]) return 0;
  if (distance_m < starts[1]) return 1;
  return 2;
}

int choose_lod(double distance_m, double radius_m, const LodSet& set, const LodDistances& d) {
  return choose_available_lod(desired_lod_for_distance(distance_m, radius_m, d), set);
}

int choose_available_lod(int desired, const LodSet& set) {
  const int want = std::clamp(desired, 0, 2);
  if (set.has(want)) return want;
  for (int i = want - 1; i >= 0; --i) {
    if (set.has(i)) return i;
  }
  for (int i = want + 1; i < 3; ++i) {
    if (set.has(i)) return i;
  }
  return -1;
}

std::filesystem::path find_stats_json(const std::filesystem::path& glb_path) {
  if (glb_path.empty()) return {};
  const auto dir = glb_path.parent_path();
  const std::string stem = glb_path.stem().string();
  std::error_code ec;
  for (const std::string& name :
       {stem + ".stats.json", stem + "_stats.json", std::string("stats.json"),
        std::string("scene_stats.json")}) {
    const auto cand = dir / name;
    if (std::filesystem::is_regular_file(cand, ec)) return cand;
  }
  return {};
}

bool parse_model_stats_json(std::string_view json, ModelStats& out, std::string* error_out) {
  JsonValue root;
  std::string perr;
  if (!JsonParser(json).parse(root, &perr) || !root.is_object()) {
    if (error_out) *error_out = perr.empty() ? "stats.json is not a JSON object" : perr;
    return false;
  }
  out.fields.clear();
  out.triangles = -1;
  out.footprint_x_m = out.footprint_z_m = -1.0;
  out.height_m = -1.0;
  out.building_id.clear();
  out.region_id.clear();
  if (const auto* id = root.get("building_id"); id && id->is_string()) {
    out.building_id = clip_text(id->as_string());
  }
  if (const auto* id = root.get("region_id"); id && id->is_string()) {
    out.region_id = clip_text(id->as_string());
  }
  constexpr std::size_t kMaxRows = 32;
  for (const auto& [key, val] : *root.as_object()) {
    if (out.fields.size() >= kMaxRows) break;
    if (val.is_object()) {
      for (const auto& [sub, sv] : *val.as_object()) {
        if (out.fields.size() >= kMaxRows) break;
        out.fields.emplace_back(clip_text(key + "." + sub), format_value(sv));
      }
      continue;
    }
    out.fields.emplace_back(clip_text(key), format_value(val));
    if (key == "triangles" && val.is_number()) {
      const double t = val.as_double();
      if (t >= 0.0 && t < 2e9) out.triangles = static_cast<int>(t);
    }
    if (key == "footprint_metres" && val.is_array()) {
      const auto* arr = val.as_array();
      if (arr->size() >= 2 && (*arr)[0].is_number() && (*arr)[1].is_number()) {
        const double x = (*arr)[0].as_double();
        const double z = (*arr)[1].as_double();
        if (std::isfinite(x) && std::isfinite(z) && x > 0.0 && z > 0.0 && x < 1e5 && z < 1e5) {
          out.footprint_x_m = x;
          out.footprint_z_m = z;
        }
      }
    }
    if (key == "height_metres" && val.is_number()) {
      const double h = val.as_double();
      if (std::isfinite(h) && h > 0.0 && h < 1e5) out.height_m = h;
    }
  }
  return true;
}

bool stats_file_is_per_model(const std::filesystem::path& glb_path,
                             const std::filesystem::path& stats_path) {
  if (glb_path.empty() || stats_path.empty()) return false;
  if (stats_path.parent_path() != glb_path.parent_path()) return false;
  const std::string stem = glb_path.stem().string();
  const std::string name = stats_path.filename().string();
  if (name == stem + ".stats.json" || name == stem + "_stats.json") return true;
  // Generic names belong to the model only in the nested `<id>/<id>.glb` layout.
  return glb_path.parent_path().filename().string() == stem;
}

bool stats_file_is_per_model(const std::filesystem::path& glb_path, const ModelStats& stats) {
  if (!stats_file_is_per_model(glb_path, stats.path)) return false;
  const std::string stem = glb_path.stem().string();
  if (!stats.building_id.empty()) return stats.building_id == stem;
  const std::string name = stats.path.filename().string();
  const bool generic = name != stem + ".stats.json" && name != stem + "_stats.json";
  return !(generic && !stats.region_id.empty() && stats.region_id == stem);
}

bool load_model_stats(const std::filesystem::path& glb_path, ModelStats& out, std::string* error_out) {
  const auto p = find_stats_json(glb_path);
  if (p.empty()) {
    if (error_out) *error_out = "no stats.json beside the model";
    return false;
  }
  std::error_code ec;
  if (std::filesystem::file_size(p, ec) > 1024u * 1024u || ec) {
    if (error_out) *error_out = "stats.json larger than 1 MB";
    return false;
  }
  std::ifstream in(p);
  if (!in.is_open()) {
    if (error_out) *error_out = "unable to open stats.json";
    return false;
  }
  std::ostringstream ss;
  ss << in.rdbuf();
  ModelStats parsed;
  if (!parse_model_stats_json(ss.str(), parsed, error_out)) return false;
  parsed.path = p;
  out = std::move(parsed);
  return true;
}

BuildingModelInfo describe_model_file(const std::filesystem::path& glb_path) {
  BuildingModelInfo info;
  info.lods = find_lod_files(glb_path);
  for (int i = 0; i < 3; ++i) {
    if (!info.lods.has(i)) continue;
    const GlbProbeResult pr = probe_gltf_file(info.lods.levels[i]);
    info.lod_triangles[i] = pr.ok ? pr.triangle_count : -1;
  }
  std::error_code ec;
  const auto sz = std::filesystem::file_size(glb_path, ec);
  if (!ec) info.file_size_bytes = static_cast<std::uint64_t>(sz);

  MeshData mesh;
  std::string err;
  if (load_glb_mesh(glb_path, mesh, &err)) {
    info.ok = true;
    info.triangles = mesh.triangle_count();
    info.material_count = static_cast<int>(mesh.materials.size()) - 1;
    info.has_bounds = true;
    info.bounds_min = mesh.bounds_min;
    info.bounds_max = mesh.bounds_max;
    info.size_m = {mesh.bounds_max.x - mesh.bounds_min.x, mesh.bounds_max.y - mesh.bounds_min.y,
                   mesh.bounds_max.z - mesh.bounds_min.z};
  } else {
    info.error = err;
    if (info.lod_triangles[0] >= 0) info.triangles = info.lod_triangles[0];
  }

  if (!find_stats_json(glb_path).empty()) {
    std::string serr;
    if (!load_model_stats(glb_path, info.stats, &serr)) info.stats_error = serr;
  }
  return info;
}

}  // namespace rp::dashboard::atlas_buildings
