#include "screens/atlas/scene/scene_plots.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <system_error>

namespace rp::dashboard::atlas_scene {

namespace {

std::string lower_trim(std::string_view s) {
  std::size_t a = 0, b = s.size();
  while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
  while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
  std::string out(s.substr(a, b - a));
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

bool safe_id(const std::string& id) {
  if (id.empty() || id.size() > 96) return false;
  for (char c : id) {
    if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-')) return false;
  }
  return true;
}

// "triangles": N from a small stats.json (one integer; no JSON parser needed).
int stats_triangles(const std::filesystem::path& p) {
  std::ifstream in(p);
  if (!in) return 0;
  std::stringstream ss;
  ss << in.rdbuf();
  const std::string text = ss.str();
  const std::size_t k = text.find("\"triangles\"");
  if (k == std::string::npos) return 0;
  std::size_t i = text.find(':', k);
  if (i == std::string::npos) return 0;
  ++i;
  while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i]))) ++i;
  long v = 0;
  bool any = false;
  while (i < text.size() && std::isdigit(static_cast<unsigned char>(text[i]))) {
    v = v * 10 + (text[i] - '0');
    any = true;
    if (v > 100000000) return 0;
    ++i;
  }
  return any ? static_cast<int>(v) : 0;
}

void scan_root(const std::filesystem::path& root, int rank, std::map<std::string, PlotEntry>& out) {
  std::error_code ec;
  if (root.empty() || !std::filesystem::is_directory(root, ec)) return;
  for (const auto& dir : std::filesystem::directory_iterator(root, ec)) {
    if (!dir.is_directory(ec)) continue;
    const std::string id = dir.path().filename().string();
    if (!safe_id(id) || lower_trim(id) != id || out.count(id)) continue;
    const auto glb = dir.path() / (id + ".glb");
    if (!std::filesystem::is_regular_file(glb, ec)) continue;
    PlotEntry e;
    e.id = id;
    e.glb = glb;
    e.rank = rank;
    if (const auto png = dir.path() / (id + ".png"); std::filesystem::is_regular_file(png, ec)) {
      e.png = png;
    }
    if (const auto st = dir.path() / "stats.json"; std::filesystem::is_regular_file(st, ec)) {
      e.stats = st;
      e.triangles = stats_triangles(st);
    }
    out.emplace(id, std::move(e));
  }
}

}  // namespace

std::filesystem::path resolve_plots_override_root() {
  const char* env = std::getenv(kPlotsOverrideEnv);
  if (!env || !env[0]) return {};
  std::error_code ec;
  const std::filesystem::path p(env);
  return std::filesystem::is_directory(p, ec) ? p : std::filesystem::path();
}

std::filesystem::path repo_plots_root(const std::filesystem::path& repo_root) {
  if (repo_root.empty()) return {};
  return repo_root / "game" / "art" / "models" / "atlas_plots";
}

std::vector<PlotEntry> discover_plots(const std::filesystem::path& repo_root,
                                      const std::filesystem::path& override_root) {
  std::map<std::string, PlotEntry> by_id;
  scan_root(override_root, 0, by_id);
  scan_root(repo_plots_root(repo_root), 1, by_id);
  std::vector<PlotEntry> out;
  out.reserve(by_id.size());
  for (auto& kv : by_id) out.push_back(std::move(kv.second));
  return out;
}

const PlotEntry* find_plot(const std::vector<PlotEntry>& plots, std::string_view building_id) {
  const std::string id = lower_trim(building_id);
  if (id.empty()) return nullptr;
  for (const auto& p : plots) {
    if (p.id == id) return &p;
  }
  return nullptr;
}

std::string plot_tier_id(PlotTier tier) {
  switch (tier) {
    case PlotTier::Billboard:
      return "billboard";
    case PlotTier::Landmark:
      return "landmark";
    case PlotTier::Plot:
      return "plot";
  }
  return "landmark";
}

PlotTier plot_tier_cap(AtlasZoomLevel level) {
  if (level == AtlasZoomLevel::Scene) return PlotTier::Plot;
  if (level == AtlasZoomLevel::Street) return PlotTier::Landmark;
  return PlotTier::Billboard;
}

PlotTier choose_plot_tier(double distance_m, double plot_radius_m, AtlasZoomLevel level) {
  const double r = std::max(0.0, plot_radius_m);
  PlotTier t = PlotTier::Billboard;
  if (distance_m < std::max(kPlotNearMinM, kPlotNearRadii * r)) {
    t = PlotTier::Plot;
  } else if (distance_m < std::max(kPlotMidMinM, kPlotMidRadii * r)) {
    t = PlotTier::Landmark;
  }
  const PlotTier cap = plot_tier_cap(level);
  return static_cast<int>(t) < static_cast<int>(cap) ? t : cap;
}

Aabb2 plot_ground_aabb(const BuildingSite& site, const ModelFit& landmark_fit,
                       const ModelBounds& b) {
  const ModelPlacement place = model_placement(site, landmark_fit);
  Aabb2 out{1e300, 1e300, -1e300, -1e300};
  for (double x : {b.min_x, b.max_x}) {
    for (double z : {b.min_z, b.max_z}) {
      const Vec3 w = place.apply(x, 0.0, z);
      out.min_x = std::min(out.min_x, w.x);
      out.max_x = std::max(out.max_x, w.x);
      out.min_z = std::min(out.min_z, w.z);
      out.max_z = std::max(out.max_z, w.z);
    }
  }
  return out;
}

bool plot_holds_landmark(const ModelBounds& p, const ModelBounds& l) {
  const double s = kPlotHoldsLandmarkSlackM;
  return p.min_x <= l.min_x + s && p.max_x >= l.max_x - s && p.min_z <= l.min_z + s &&
         p.max_z >= l.max_z - s;
}

void fit_site_plot(const BuildingSite& site, const ModelFit& landmark_fit,
                   const ModelBounds& landmark_bounds, bool landmark_ok,
                   const ModelBounds* plot_bounds, int plot_triangles, SitePlot& plot) {
  plot.ok = false;
  if (!plot.has_plot) return;
  if (!landmark_ok) {
    plot.warnings.push_back(site.id + ": plot " + plot.entry.glb.string() +
                            " not drawn: its bare landmark did not load (no fit to place it by)");
    return;
  }
  if (!plot_bounds || !plot_bounds->plausible()) {
    plot.warnings.push_back(site.id + ": plot " + plot.entry.glb.string() +
                            " has no readable or plausible mesh; drawing the bare landmark");
    return;
  }
  if (!plot_holds_landmark(*plot_bounds, landmark_bounds)) {
    plot.warnings.push_back(site.id + ": plot " + plot.entry.glb.string() +
                            " does not hold its landmark's footprint; drawing the bare landmark");
    return;
  }
  plot.bounds = *plot_bounds;
  plot.ground = plot_ground_aabb(site, landmark_fit, *plot_bounds);
  plot.radius_m = 0.5 * std::hypot(plot.ground.max_x - plot.ground.min_x,
                                   plot.ground.max_z - plot.ground.min_z);
  if (plot_triangles > 0) plot.triangles = plot_triangles;
  if (plot.triangles <= 0) plot.triangles = plot.entry.triangles;
  plot.ok = true;
}

int resolve_plot_grounds(const std::vector<BuildingSite>& sites, std::vector<SitePlot>& plots,
                         double padding_m) {
  int fallbacks = 0;
  std::vector<std::size_t> kept;
  for (std::size_t i = 0; i < sites.size() && i < plots.size(); ++i) {
    SitePlot& p = plots[i];
    if (!sites[i].placed || !p.ok) continue;
    std::string hit;
    for (std::size_t j = 0; j < sites.size() && hit.empty(); ++j) {
      if (j == i || !sites[j].placed) continue;
      if (aabb_overlap(p.ground, site_aabb(sites[j]), padding_m)) hit = sites[j].id;
    }
    for (std::size_t k : kept) {
      if (!hit.empty()) break;
      if (aabb_overlap(p.ground, plots[k].ground, padding_m)) hit = sites[k].id + " (plot)";
    }
    if (!hit.empty()) {
      p.ok = false;
      p.ground_conflict = true;
      p.conflict_with = hit;
      p.warnings.push_back(sites[i].id + ": plot ground overlaps " + hit +
                           "; drawing the bare landmark");
      ++fallbacks;
      continue;
    }
    kept.push_back(i);
  }
  return fallbacks;
}

std::vector<BuildingSite> layout_sites(const std::vector<BuildingSite>& sites,
                                       const std::vector<SitePlot>& plots) {
  std::vector<BuildingSite> out = sites;
  for (std::size_t i = 0; i < out.size() && i < plots.size(); ++i) {
    if (!out[i].placed || !plots[i].ok) continue;
    const Aabb2& g = plots[i].ground;
    out[i].east_m = 0.5 * (g.min_x + g.max_x);
    out[i].south_m = 0.5 * (g.min_z + g.max_z);
    out[i].footprint.east_m = g.max_x - g.min_x;
    out[i].footprint.south_m = g.max_z - g.min_z;
  }
  return out;
}

PlotStreamPlan plan_plot_streaming(std::vector<PlotStreamRequest> requests, int budget,
                                   int max_plots) {
  std::stable_sort(requests.begin(), requests.end(),
                   [](const PlotStreamRequest& a, const PlotStreamRequest& b) {
                     return a.distance_m < b.distance_m;
                   });
  PlotStreamPlan plan;
  for (const auto& r : requests) {
    const int tris = std::max(0, r.triangles);
    if (static_cast<int>(plan.full.size()) < max_plots && plan.triangles + tris <= budget) {
      plan.full.push_back(r.site);
      plan.triangles += tris;
    } else {
      plan.demoted.push_back(r.site);
    }
  }
  return plan;
}

}  // namespace rp::dashboard::atlas_scene
