#pragma once

// Qt-free: Codex plots (a landmark standing on its own ground) as the street scene's map
// pieces. A plot lives at <root>/<id>/<id>.glb with <id>.png (billboard) and stats.json, and
// is matched to the world_map building of the same id. Roots, first wins per id:
//   1. $RP_ATLAS_PLOTS_DIR/<id>/ (dev override, only when set and a directory)
//   2. <repo>/game/art/models/atlas_plots/<id>/
// The bare landmark (game/art/models/atlas/<region>/) stays the site's collision box, icon
// and marker; the plot is drawn 1:1 through the landmark's own fit, so the building inside
// the plot lands exactly where the bare landmark stands.
//
// Per frame a site draws one tier: Billboard (the plot PNG), Landmark (the bare GLB LODs) or
// Plot (the full plot GLB). The zoom level caps the tier, camera distance lowers it, and the
// streaming plan keeps full plots within kPlotTriangleBudget, nearest first.

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "scene_nav_model.hpp"
#include "scene_placement.hpp"

namespace rp::dashboard::atlas_scene {

inline constexpr const char* kPlotsOverrideEnv = "RP_ATLAS_PLOTS_DIR";
// Full plots drawn in one frame: at most this many triangles and this many plots. One plot is
// 27k-59k triangles (16 plots, 756k in all); the densest region holds three (150k).
inline constexpr int kPlotTriangleBudget = 110000;
inline constexpr int kMaxStreamedPlots = 2;
// Plot below max(kPlotNearMinM, kPlotNearRadii x plot radius); Landmark below
// max(kPlotMidMinM, kPlotMidRadii x plot radius); Billboard beyond.
inline constexpr double kPlotNearMinM = 105.0;
inline constexpr double kPlotNearRadii = 2.6;
inline constexpr double kPlotMidMinM = 160.0;
inline constexpr double kPlotMidRadii = 4.5;
// Slack when checking that the plot holds its landmark's footprint (metres).
inline constexpr double kPlotHoldsLandmarkSlackM = 1.0;

struct PlotEntry {
  std::string id;
  std::filesystem::path glb;
  std::filesystem::path png;    // empty when missing
  std::filesystem::path stats;  // empty when missing
  int triangles = 0;            // stats.json "triangles" (0: unknown until loaded)
  int rank = -1;                // 0 override, 1 repo
};

// $RP_ATLAS_PLOTS_DIR when it names a directory, else empty.
std::filesystem::path resolve_plots_override_root();
// <repo>/game/art/models/atlas_plots.
std::filesystem::path repo_plots_root(const std::filesystem::path& repo_root);

// Every <id>/<id>.glb under the override root, then the repo root; sorted by id, one per id.
std::vector<PlotEntry> discover_plots(const std::filesystem::path& repo_root,
                                      const std::filesystem::path& override_root);
// The plot whose id equals building_id (case-insensitive, trimmed); nullptr when none.
const PlotEntry* find_plot(const std::vector<PlotEntry>& plots, std::string_view building_id);

enum class PlotTier { Billboard = 0, Landmark = 1, Plot = 2 };
std::string plot_tier_id(PlotTier tier);  // "billboard" / "landmark" / "plot"

// Highest tier a zoom level allows: Scene -> Plot, Street -> Landmark, coarser -> Billboard.
PlotTier plot_tier_cap(AtlasZoomLevel level);
// Tier from the camera distance to the plot centre, capped by the zoom level.
PlotTier choose_plot_tier(double distance_m, double plot_radius_m, AtlasZoomLevel level);

// What the scene knows about one site's plot.
struct SitePlot {
  bool has_plot = false;         // a plot with this id was discovered
  bool ok = false;               // loaded, plausible, holds the landmark, ground clear
  bool ground_conflict = false;  // ground overlaps another site: the bare landmark is drawn
  std::string conflict_with;
  PlotEntry entry;
  ModelBounds bounds;            // plot mesh bounds (model space)
  Aabb2 ground;                  // world ground box of the plot, placed through the landmark fit
  double radius_m = 0.0;         // half the ground diagonal
  int triangles = 0;
  std::vector<std::string> warnings;
};

// World ground box of plot_bounds drawn through the landmark's placement on site.
Aabb2 plot_ground_aabb(const BuildingSite& site, const ModelFit& landmark_fit,
                       const ModelBounds& plot_bounds);

// True when plot_bounds holds landmark_bounds on X/Z (with kPlotHoldsLandmarkSlackM slack).
bool plot_holds_landmark(const ModelBounds& plot_bounds, const ModelBounds& landmark_bounds);

// Fills plot.bounds/ground/radius/ok for a site whose landmark resolved to landmark_fit.
// A plot that did not load, is implausible or does not hold the landmark stays !ok.
void fit_site_plot(const BuildingSite& site, const ModelFit& landmark_fit,
                   const ModelBounds& landmark_bounds, bool landmark_ok,
                   const ModelBounds* plot_bounds, int plot_triangles, SitePlot& plot);

// Ground check, separate from the landmark overlap check. In site order, a ready plot keeps
// its ground only when that ground stays padding_m clear of every other placed site's
// landmark footprint and of every plot ground already kept; otherwise it is marked
// ground_conflict (ok = false) and the site draws its bare landmark. Returns the number of
// fallbacks.
int resolve_plot_grounds(const std::vector<BuildingSite>& sites, std::vector<SitePlot>& plots,
                         double padding_m = kOverlapPaddingM);

// Copy of the sites for layout (street corner, paths, framing, Walk eye): a site with a kept
// plot stands on its plot ground instead of its landmark footprint.
std::vector<BuildingSite> layout_sites(const std::vector<BuildingSite>& sites,
                                       const std::vector<SitePlot>& plots);

struct PlotStreamRequest {
  std::size_t site = 0;
  double distance_m = 0.0;
  int triangles = 0;
};
struct PlotStreamPlan {
  std::vector<std::size_t> full;     // drawn as full plots (nearest first)
  std::vector<std::size_t> demoted;  // wanted Plot, drawn as Landmark (over budget)
  int triangles = 0;                 // sum over full
};
// Nearest first: a request joins full while the triangle sum stays within budget and
// fewer than max_plots are full; the rest are demoted. A single plot over the whole budget
// is demoted.
PlotStreamPlan plan_plot_streaming(std::vector<PlotStreamRequest> requests,
                                   int budget = kPlotTriangleBudget,
                                   int max_plots = kMaxStreamedPlots);

}  // namespace rp::dashboard::atlas_scene
