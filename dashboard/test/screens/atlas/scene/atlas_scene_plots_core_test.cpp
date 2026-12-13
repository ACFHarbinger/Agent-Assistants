// Plot discovery, id matching, ground fallback, tier choice and streaming (scene_plots.hpp).
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <string>
#include <vector>

#include "screens/atlas/scene/scene_placement.hpp"
#include "screens/atlas/scene/scene_plots.hpp"

using namespace rp::dashboard::atlas_scene;
namespace fs = std::filesystem;

namespace {

int failures = 0;

void check(bool cond, const std::string& label) {
  if (!cond) {
    std::cerr << "FAIL: " << label << "\n";
    ++failures;
  }
}

void touch(const fs::path& p, const std::string& text = "x") {
  fs::create_directories(p.parent_path());
  std::ofstream(p) << text;
}

void test_discovery() {
  const fs::path root = fs::temp_directory_path() / "rp_atlas_plots_core_test";
  fs::remove_all(root);
  const fs::path repo = root / "repo";
  const fs::path plots = repo / "game" / "art" / "models" / "atlas_plots";
  const fs::path over = root / "override";
  touch(plots / "alpha" / "alpha.glb");
  touch(plots / "alpha" / "alpha.png");
  touch(plots / "alpha" / "stats.json", "{\"triangles\": 51294, \"glb_bytes\": 2686540}");
  touch(plots / "beta" / "beta.glb");
  touch(plots / "gamma" / "not_gamma.glb");  // no <id>.glb: not a plot
  touch(plots / "Delta" / "Delta.glb");      // ids are lower case
  touch(plots / "stray.glb");                // loose file, not a plot folder
  touch(over / "alpha" / "alpha.glb");
  touch(over / "alpha" / "stats.json", "{ \"triangles\" : 7 }");

  const auto found = discover_plots(repo, over);
  check(found.size() == 2, "two plot folders found (alpha, beta)");
  const PlotEntry* a = find_plot(found, "alpha");
  const PlotEntry* b = find_plot(found, "  BETA ");
  check(a && a->rank == 0 && a->glb == over / "alpha" / "alpha.glb", "override wins alpha");
  check(a && a->triangles == 7, "override stats.json triangles");
  check(a && a->png.empty(), "override alpha has no png (the repo one is not mixed in)");
  check(b && b->rank == 1 && b->triangles == 0 && b->stats.empty(), "beta from the repo, no stats");
  check(!find_plot(found, "gamma") && !find_plot(found, "delta") && !find_plot(found, ""),
        "gamma, Delta and empty id do not match");

  const auto repo_only = discover_plots(repo, {});
  const PlotEntry* ra = find_plot(repo_only, "alpha");
  check(ra && ra->rank == 1 && ra->triangles == 51294 && ra->png == plots / "alpha" / "alpha.png",
        "repo alpha: png and stats triangles");
  check(discover_plots({}, {}).empty(), "no roots: no plots");
  fs::remove_all(root);
}

// Every committed plot matches a world_map building id, and every building has a plot.
void test_repo_plots_match_world_map() {
#ifdef RP_ATLAS_REPO_ROOT
  const fs::path repo = RP_ATLAS_REPO_ROOT;
  const fs::path wm = repo / "game" / "data" / "world_map" / "world_map.json";
  const auto plots = discover_plots(repo, {});
  std::vector<BuildingSite> sites;
  if (plots.empty() || !load_world_map_sites(wm, "", sites)) {
    std::cout << "plots: no repo plots or world map, match check skipped\n";
    return;
  }
  std::set<std::string> ids;
  for (const auto& s : sites) ids.insert(s.id);
  for (const auto& p : plots) {
    check(ids.count(p.id) == 1, "plot " + p.id + " matches a world_map building");
    check(!p.png.empty() && !p.stats.empty() && p.triangles > 0, "plot " + p.id + " has png+stats");
  }
  for (const auto& s : sites) check(find_plot(plots, s.id) != nullptr, s.id + " has a plot");
  std::cout << "plots: " << plots.size() << " repo plots matched to " << sites.size()
            << " world_map buildings\n";
#endif
}

BuildingSite site_at(const std::string& id, double east, double south, double fx, double fz) {
  BuildingSite s;
  s.id = id;
  s.placed = true;
  s.east_m = east;
  s.south_m = south;
  s.footprint = {fx, fz, 10.0};
  return s;
}

void test_fit_and_ground_fallback() {
  const ModelBounds landmark{-10.0, 0.0, -8.0, 10.0, 12.0, 8.0};
  const ModelBounds plot{-18.0, -3.0, -14.0, 20.0, 12.0, 18.0};  // larger, off-centre ground
  const ModelFit fit = fit_model(landmark);
  check(plot_holds_landmark(plot, landmark), "plot holds its landmark");
  check(!plot_holds_landmark({-5.0, 0.0, -5.0, 5.0, 1.0, 5.0}, landmark), "small plot rejected");

  std::vector<BuildingSite> sites = {site_at("a", 0.0, 0.0, 20.0, 16.0),
                                     site_at("b", 34.0, 0.0, 20.0, 16.0),
                                     site_at("c", 200.0, 0.0, 20.0, 16.0)};
  std::vector<SitePlot> plots(3);
  for (std::size_t i = 0; i < 3; ++i) {
    plots[i].has_plot = true;
    plots[i].entry.id = sites[i].id;
    fit_site_plot(sites[i], fit, landmark, true, &plot, 40000, plots[i]);
    check(plots[i].ok && plots[i].triangles == 40000, "plot " + sites[i].id + " fits");
  }
  // Re-centred through the landmark fit: the plot keeps its offset from the building.
  check(std::abs(plots[0].ground.min_x + 18.0) < 1e-9 && std::abs(plots[0].ground.max_z - 18.0) < 1e-9,
        "plot ground placed through the landmark's centre");
  // a/b landmarks are 14 m apart (clear), but a's ground reaches x=20 and b's starts at 16.
  check(find_overlaps(sites).empty(), "landmark footprints do not overlap");
  const int fb = resolve_plot_grounds(sites, plots);
  check(fb == 1, "one ground fallback");
  check(plots[0].ok && !plots[1].ok && plots[1].ground_conflict && plots[2].ok,
        "a keeps its plot, b falls back to its landmark, c is clear");
  check(plots[1].conflict_with == "a (plot)", "b conflicts with a's plot ground");

  // A plot ground that covers a neighbour's bare landmark falls back too.
  std::vector<BuildingSite> near = {site_at("a", 0.0, 0.0, 20.0, 16.0),
                                    site_at("n", 24.0, 0.0, 10.0, 10.0)};
  std::vector<SitePlot> np(2);
  np[0].has_plot = true;
  fit_site_plot(near[0], fit, landmark, true, &plot, 1, np[0]);
  check(resolve_plot_grounds(near, np) == 1 && np[0].conflict_with == "n",
        "ground over a neighbour landmark falls back");

  const auto lay = layout_sites(sites, plots);
  check(std::abs(lay[0].footprint.east_m - 38.0) < 1e-9 && std::abs(lay[0].east_m - 1.0) < 1e-9,
        "layout uses the kept plot ground");
  check(std::abs(lay[1].footprint.east_m - 20.0) < 1e-9, "fallback site keeps its footprint");

  SitePlot bad;
  bad.has_plot = true;
  fit_site_plot(sites[0], fit, landmark, false, &plot, 1, bad);
  check(!bad.ok && !bad.warnings.empty(), "no landmark fit: plot not drawn");
  fit_site_plot(sites[0], fit, landmark, true, nullptr, 1, bad);
  check(!bad.ok, "unreadable plot: landmark drawn");
}

void test_tiers_and_streaming() {
  const double r = 28.0;  // a ~40 x 40 m plot
  check(choose_plot_tier(40.0, r, AtlasZoomLevel::Scene) == PlotTier::Plot, "near: plot");
  check(choose_plot_tier(130.0, r, AtlasZoomLevel::Scene) == PlotTier::Landmark, "mid: landmark");
  check(choose_plot_tier(200.0, r, AtlasZoomLevel::Scene) == PlotTier::Billboard, "far: billboard");
  check(choose_plot_tier(40.0, r, AtlasZoomLevel::Street) == PlotTier::Landmark,
        "Street caps at landmark");
  check(choose_plot_tier(40.0, r, AtlasZoomLevel::District) == PlotTier::Billboard,
        "District caps at billboard");
  check(choose_plot_tier(120.0, 51.0, AtlasZoomLevel::Scene) == PlotTier::Plot,
        "a big plot stays full farther out (radius-scaled)");
  check(plot_tier_id(PlotTier::Billboard) == "billboard" && plot_tier_id(PlotTier::Plot) == "plot",
        "tier ids");

  // The densest region: three plots, 150k triangles, against the 110k budget.
  const auto plan = plan_plot_streaming({{0, 80.0, 51294}, {1, 30.0, 51750}, {2, 50.0, 47370}});
  check(plan.full.size() == 2 && plan.full[0] == 1 && plan.full[1] == 2, "nearest two streamed");
  check(plan.demoted.size() == 1 && plan.demoted[0] == 0, "farthest demoted");
  check(plan.triangles == 99120 && plan.triangles <= kPlotTriangleBudget, "within budget");
  const auto big = plan_plot_streaming({{0, 1.0, kPlotTriangleBudget + 1}, {1, 2.0, 1000}});
  check(big.demoted.size() == 1 && big.full.size() == 1 && big.full[0] == 1,
        "a plot over the whole budget is demoted, the next still streams");
  check(plan_plot_streaming({}).full.empty(), "no requests");
}

}  // namespace

int main() {
  test_discovery();
  test_repo_plots_match_world_map();
  test_fit_and_ground_fallback();
  test_tiers_and_streaming();
  if (failures) {
    std::cerr << failures << " failure(s)\n";
    return 1;
  }
  std::cout << "atlas_scene_plots_core_tests: ok\n";
  return 0;
}
