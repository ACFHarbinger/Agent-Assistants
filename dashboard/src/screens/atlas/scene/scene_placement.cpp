#include "scene_placement.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <locale>
#include <sstream>

#include "scene_placement_detail.hpp"
#include "screens/atlas/common/atlas_json.hpp"

namespace rp::dashboard::atlas_scene {

namespace {

using namespace detail_placement;

using rp::dashboard::atlas_json::JsonParser;
using rp::dashboard::atlas_json::JsonValue;

std::string sanitize_id(std::string_view raw) {
  std::string out;
  for (unsigned char c : raw) {
    if (std::isalnum(c) || c == '_' || c == '-') {
      out.push_back(static_cast<char>(std::tolower(c)));
    }
  }
  return out;
}

std::string humanize(std::string_view slug) {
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
  return out;
}

bool parse_world_uv(const JsonValue& item, double& u, double& v) {
  const JsonValue* uv = item.get("world_uv");
  if (!uv || !uv->is_array()) return false;
  const auto* arr = uv->as_array();
  if (!arr || arr->size() < 2) return false;
  if (!(*arr)[0].is_number() || !(*arr)[1].is_number()) return false;
  u = (*arr)[0].as_double();
  v = (*arr)[1].as_double();
  return std::isfinite(u) && std::isfinite(v);
}

// |cos| and |sin| of a yaw, exact on quarter turns so 90° swaps axes without float dust.
void abs_cos_sin(double yaw_deg, double& c, double& s) {
  if (!std::isfinite(yaw_deg)) yaw_deg = 0.0;
  double a = std::fmod(yaw_deg, 360.0);
  if (a < 0.0) a += 360.0;
  const double q = std::round(a / 90.0);
  if (std::fabs(a - q * 90.0) < 1e-6) {
    const bool odd = (static_cast<int>(q) % 2) != 0;
    c = odd ? 0.0 : 1.0;
    s = odd ? 1.0 : 0.0;
    return;
  }
  const double r = a * kPi / 180.0;
  c = std::fabs(std::cos(r));
  s = std::fabs(std::sin(r));
}

bool finite_positive(double v) {
  return std::isfinite(v) && v > 0.0;
}

// One decimal, always with a '.' (QApplication sets the C locale from the environment).
std::string fmt1(double v) {
  std::ostringstream ss;
  ss.imbue(std::locale::classic());
  ss << std::fixed << std::setprecision(1) << v;
  return ss.str();
}

}  // namespace

bool ModelBounds::valid() const {
  for (double v : {min_x, min_y, min_z, max_x, max_y, max_z}) {
    if (!std::isfinite(v)) return false;
  }
  const double sx = max_x - min_x;
  const double sy = max_y - min_y;
  const double sz = max_z - min_z;
  return sx > 1e-3 && sz > 1e-3 && sy >= 0.0 && sx < 1e5 && sy < 1e5 && sz < 1e5;
}

bool ModelBounds::plausible() const {
  return valid() && max_x - min_x <= kMaxModelExtentM && max_y - min_y <= kMaxModelExtentM &&
         max_z - min_z <= kMaxModelExtentM;
}

ModelBounds merge_bounds(const ModelBounds& a, const ModelBounds& b) {
  return {std::min(a.min_x, b.min_x), std::min(a.min_y, b.min_y), std::min(a.min_z, b.min_z),
          std::max(a.max_x, b.max_x), std::max(a.max_y, b.max_y), std::max(a.max_z, b.max_z)};
}

double model_ground_y(const ModelBounds& b) {
  if (b.min_y >= 0.0 || b.max_y <= 0.0) return b.min_y;
  const double buried = -b.min_y;
  return buried <= kMaxBuriedFrac * (b.max_y - b.min_y) ? 0.0 : b.min_y;
}

Footprint footprint_for_kind(std::string_view kind) {
  // Rounded LOD0 sizes of the current model generation (east × south × height, metres).
  const std::string k(kind);
  if (k == "harbour_town") return {30.0, 28.0, 13.0};   // island harbour town 29.7 × 27.5 × 13.2
  if (k == "temple") return {25.0, 23.0, 10.0};         // hydrangea temple 24.6 × 22.6 × 10.0
  if (k == "ruins") return {30.0, 27.0, 10.0};          // dead capital 29.5 × 27.1 × 9.9
  if (k == "spires") return {26.0, 28.0, 36.0};         // gothic spires 25.8 × 28.0 × 36.3
  if (k == "shrine_gate") return {20.0, 24.0, 11.0};    // weathered torii 19.5 × 23.6 × 11.3
  if (k == "courtyard") return {28.0, 28.0, 11.0};      // academy courtyard 28.4 × 28.4 × 11.4
  if (k == "academy") return {37.0, 20.0, 35.0};        // academy halls 37.0 × 19.5 × 34.9
  if (k == "gallery" || k == "gallery_hall") return {39.0, 28.0, 17.0};  // 39.0 × 28.0 × 17.0
  if (k == "hall" || k == "sparring") return {28.0, 20.0, 15.0};  // sparring 27.7 × 20.4 × 14.8
  if (k == "salon") return {20.0, 21.0, 16.0};          // velvet salon 19.6 × 21.2 × 16.0
  if (k == "citadel") return {38.0, 42.0, 37.0};        // sanctum citadel 38.0 × 42.0 × 36.9
  if (k == "villa") return {33.0, 23.0, 21.0};          // alchemist villa 32.8 × 22.7 × 20.5
  if (k == "compound") return {37.0, 33.0, 13.0};       // annex compound 37.4 × 33.3 × 13.5
  return {28.0, 24.0, 14.0};                            // typical size of the generation
}

std::string footprint_source_id(FootprintSource source) {
  switch (source) {
    case FootprintSource::Mesh:
      return "mesh";
    case FootprintSource::Stats:
      return "stats";
    case FootprintSource::Kind:
      return "kind";
  }
  return "kind";
}

Footprint footprint_from_size(double size_x_m, double size_z_m, double height_m, double yaw_deg) {
  double c = 1.0;
  double s = 0.0;
  abs_cos_sin(yaw_deg, c, s);
  Footprint f;
  f.east_m = c * size_x_m + s * size_z_m;
  f.south_m = s * size_x_m + c * size_z_m;
  f.height_m = height_m;
  return f;
}

Footprint footprint_from_bounds(const ModelBounds& b, double yaw_deg) {
  return footprint_from_size(b.max_x - b.min_x, b.max_z - b.min_z, b.max_y - model_ground_y(b),
                             yaw_deg);
}

ModelFit fit_model(const ModelBounds& b) {
  ModelFit fit;
  const double sx = b.max_x - b.min_x;
  const double sz = b.max_z - b.min_z;
  fit.centre_x = 0.5 * (b.min_x + b.max_x);
  fit.centre_z = 0.5 * (b.min_z + b.max_z);
  fit.floor_y = model_ground_y(b);
  fit.scale = 1.0;
  fit.height_m = b.max_y - fit.floor_y;
  fit.radius_m = 0.5 * std::sqrt(sx * sx + fit.height_m * fit.height_m + sz * sz);
  return fit;
}

ModelPlacement model_placement(const BuildingSite& site, const ModelFit& fit) {
  ModelPlacement m;
  m.east_m = site.east_m;
  m.south_m = site.south_m;
  double yaw = std::isfinite(site.yaw_deg) ? std::fmod(site.yaw_deg, 360.0) : 0.0;
  if (yaw < 0.0) yaw += 360.0;
  const double q = std::round(yaw / 90.0);
  if (std::fabs(yaw - q * 90.0) < 1e-6) {
    // Exact on quarter turns, like the footprint, so the drawn mesh fills the box exactly.
    static constexpr double kCos[4] = {1.0, 0.0, -1.0, 0.0};
    static constexpr double kSin[4] = {0.0, 1.0, 0.0, -1.0};
    const int k = static_cast<int>(q) % 4;
    m.cos_yaw = kCos[k];
    m.sin_yaw = kSin[k];
  } else {
    m.cos_yaw = std::cos(yaw * kPi / 180.0);
    m.sin_yaw = std::sin(yaw * kPi / 180.0);
  }
  m.centre_x = fit.centre_x;
  m.centre_z = fit.centre_z;
  m.floor_y = fit.floor_y;
  m.scale = fit.scale;
  return m;
}

FootprintSource resolve_footprint(BuildingSite& site, const FootprintEvidence& ev,
                                  const Footprint* fallback) {
  const Footprint kind = footprint_for_kind(site.kind);
  const bool stats_ok = ev.has_stats_size && finite_positive(ev.stats_x_m) &&
                        finite_positive(ev.stats_z_m) && ev.stats_x_m <= kMaxModelExtentM &&
                        ev.stats_z_m <= kMaxModelExtentM && ev.stats_height_m <= kMaxModelExtentM;
  if (ev.has_mesh_bounds && ev.mesh_bounds.plausible()) {
    site.footprint = footprint_from_bounds(ev.mesh_bounds, site.yaw_deg);
    site.footprint_source = FootprintSource::Mesh;
  } else if (stats_ok) {
    const double h = finite_positive(ev.stats_height_m) ? ev.stats_height_m : kind.height_m;
    site.footprint = footprint_from_size(ev.stats_x_m, ev.stats_z_m, h, site.yaw_deg);
    site.footprint_source = FootprintSource::Stats;
  } else if (fallback && finite_positive(fallback->east_m) && finite_positive(fallback->south_m)) {
    site.footprint = *fallback;
    if (!finite_positive(site.footprint.height_m)) site.footprint.height_m = kind.height_m;
    site.footprint_source = FootprintSource::Kind;
  } else {
    site.footprint = footprint_from_size(kind.east_m, kind.south_m, kind.height_m, site.yaw_deg);
    site.footprint_source = FootprintSource::Kind;
  }
  return site.footprint_source;
}

FootprintSourceCounts count_footprint_sources(const std::vector<BuildingSite>& sites) {
  FootprintSourceCounts n;
  for (const auto& s : sites) {
    if (!s.placed) continue;
    switch (s.footprint_source) {
      case FootprintSource::Mesh:
        ++n.mesh;
        break;
      case FootprintSource::Stats:
        ++n.stats;
        break;
      case FootprintSource::Kind:
        ++n.kind;
        break;
    }
  }
  return n;
}

std::string describe_footprint_sources(const FootprintSourceCounts& n) {
  return "footprints " + std::to_string(n.mesh) + " mesh · " + std::to_string(n.stats) +
         " stats · " + std::to_string(n.kind) + " kind";
}

BuildingLodTier building_lod_for_level(AtlasZoomLevel level) {
  switch (level) {
    case AtlasZoomLevel::Scene:
      return BuildingLodTier::Full;
    case AtlasZoomLevel::Street:
      return BuildingLodTier::Street;
    default:
      return BuildingLodTier::District;
  }
}

void uv_to_east_south(double world_u, double world_v, double origin_u, double origin_v,
                      double meters_per_uv, double& east_m, double& south_m) {
  east_m = (world_u - origin_u) * meters_per_uv;
  south_m = (world_v - origin_v) * meters_per_uv;
}

Aabb2 site_aabb(const BuildingSite& site) {
  const double hx = site.footprint.east_m * 0.5;
  const double hz = site.footprint.south_m * 0.5;
  return {site.east_m - hx, site.south_m - hz, site.east_m + hx, site.south_m + hz};
}

Aabb2 piece_aabb(const SurroundingPiece& piece) {
  double c = 1.0;
  double s = 0.0;
  abs_cos_sin(piece.yaw_deg, c, s);
  const double hx = 0.5 * (c * piece.w + s * piece.d);
  const double hz = 0.5 * (s * piece.w + c * piece.d);
  return {piece.x - hx, piece.z - hz, piece.x + hx, piece.z + hz};
}

double aabb_separation(const Aabb2& a, const Aabb2& b) {
  const double gx = std::max(a.min_x, b.min_x) - std::min(a.max_x, b.max_x);
  const double gz = std::max(a.min_z, b.min_z) - std::min(a.max_z, b.max_z);
  return std::max(gx, gz);
}

bool aabb_overlap(const Aabb2& a, const Aabb2& b, double padding_m) {
  return aabb_separation(a, b) < padding_m;
}

double aabb_overlap_depth(const Aabb2& a, const Aabb2& b) {
  const double ox = std::min(a.max_x, b.max_x) - std::max(a.min_x, b.min_x);
  const double oz = std::min(a.max_z, b.max_z) - std::max(a.min_z, b.min_z);
  if (ox <= 0.0 || oz <= 0.0) return 0.0;
  return std::min(ox, oz);
}

void place_buildings(std::vector<BuildingSite>& sites, double origin_u, double origin_v,
                     double meters_per_uv) {
  for (auto& site : sites) {
    if (!site.has_world_uv) {
      site.placed = false;
      site.skip_reason = "missing world_uv";
      continue;
    }
    if (site.footprint.east_m <= 0.0 || site.footprint.south_m <= 0.0) {
      site.footprint = footprint_for_kind(site.kind);
      site.footprint_source = FootprintSource::Kind;
    }
    uv_to_east_south(site.world_u, site.world_v, origin_u, origin_v, meters_per_uv, site.east_m,
                     site.south_m);
    site.placed = true;
    site.skip_reason.clear();
  }
}

std::vector<OverlapHit> find_overlaps(const std::vector<BuildingSite>& sites, double padding_m) {
  std::vector<OverlapHit> hits;
  for (std::size_t i = 0; i < sites.size(); ++i) {
    if (!sites[i].placed) continue;
    const Aabb2 a = site_aabb(sites[i]);
    for (std::size_t j = i + 1; j < sites.size(); ++j) {
      if (!sites[j].placed) continue;
      const double sep = aabb_separation(a, site_aabb(sites[j]));
      if (sep < padding_m) {
        hits.push_back({sites[i].id, sites[j].id, -sep});
      }
    }
  }
  return hits;
}

std::string describe_overlaps(const std::vector<OverlapHit>& hits, std::size_t max_listed) {
  if (hits.empty()) return {};
  std::string out = std::to_string(hits.size()) + (hits.size() == 1 ? " overlap: " : " overlaps: ");
  const std::size_t listed = std::min(hits.size(), std::max<std::size_t>(1, max_listed));
  for (std::size_t i = 0; i < listed; ++i) {
    const OverlapHit& h = hits[i];
    if (i > 0) out += ", ";
    out += h.id_a + "/" + h.id_b + " ";
    out += h.overlap_m > 0.0 ? fmt1(h.overlap_m) + " m" : "gap " + fmt1(-h.overlap_m) + " m";
  }
  if (hits.size() > listed) out += ", +" + std::to_string(hits.size() - listed) + " more";
  return out;
}

bool all_coordinates_resolved(const std::vector<BuildingSite>& sites) {
  if (sites.empty()) return true;
  for (const auto& s : sites) {
    if (!s.placed) return false;
  }
  return true;
}

bool load_world_map_sites(const std::filesystem::path& world_map_json, std::string_view region_id,
                          std::vector<BuildingSite>& out) {
  out.clear();
  const std::string want = sanitize_id(region_id);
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

  bool any_region = false;
  for (const auto& reg : *regions->as_array()) {
    if (!reg.is_object()) continue;
    const std::string rid = sanitize_id(reg.str_or("id"));
    if (rid.empty()) continue;
    if (!want.empty() && rid != want) continue;
    any_region = true;
    const auto* blds = reg.get("buildings");
    if (!blds || !blds->is_array()) continue;
    for (const auto& item : *blds->as_array()) {
      if (!item.is_object()) continue;
      BuildingSite site;
      site.region_id = rid;
      site.id = sanitize_id(item.str_or("id"));
      if (site.id.empty()) continue;
      site.title = item.str_or("title");
      if (site.title.empty()) site.title = humanize(site.id);
      site.kind = item.str_or("kind");
      site.footprint = footprint_for_kind(site.kind);
      site.footprint_source = FootprintSource::Kind;
      double u = 0.0;
      double v = 0.0;
      if (parse_world_uv(item, u, v)) {
        site.world_u = u;
        site.world_v = v;
        site.has_world_uv = true;
      }
      out.push_back(std::move(site));
    }
    if (!want.empty()) return true;
  }
  return want.empty() ? any_region : false;
}

std::string surrounding_kind_id(SurroundingKind kind) {
  switch (kind) {
    case SurroundingKind::Ground:
      return "ground";
    case SurroundingKind::Pavement:
      return "pavement";
    case SurroundingKind::Curb:
      return "curb";
    case SurroundingKind::Path:
      return "path";
    case SurroundingKind::Lamp:
      return "lamp";
    case SurroundingKind::Crate:
      return "crate";
    case SurroundingKind::Drain:
      return "drain";
  }
  return "ground";
}

int scene_glb_lod(double distance_m, double radius_m, int tier_floor,
                  const rp::dashboard::atlas_buildings::LodSet& lods) {
  namespace ab = rp::dashboard::atlas_buildings;
  const int by_distance = ab::desired_lod_for_distance(distance_m, radius_m, kSceneLodDistances);
  return ab::choose_available_lod(std::max(by_distance, std::clamp(tier_floor, 0, 2)), lods);
}

}  // namespace rp::dashboard::atlas_scene
