// AtlasSceneViewport model resolution, plot tiers, layout and placement reloads.
#include "scene_viewport.hpp"

#include <QApplication>
#include <QClipboard>
#include <QDebug>
#include <QFontMetrics>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QPainter>
#include <QPen>
#include <QPointer>
#include <QPolygonF>
#include <QPushButton>
#include <QResizeEvent>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <limits>

#include "screens/atlas/buildings/atlas_building_model.hpp"
#include "screens/atlas/shell/atlas_index_model.hpp"

namespace rp::dashboard::atlas_scene {

namespace {

namespace ab = rp::dashboard::atlas_buildings;

}  // namespace

const std::vector<BuildingSite>& AtlasSceneViewport::layout_or_sites() const {
  return layout_sites_.size() == sites_.size() ? layout_sites_ : sites_;
}

int AtlasSceneViewport::plot_ground_fallback_count() const {
  int n = 0;
  for (const auto& sp : site_plots_) {
    if (sp.ground_conflict) ++n;
  }
  return n;
}

std::vector<PlotTier> AtlasSceneViewport::plot_frame(PlotStreamPlan* plan_out) const {
  std::vector<PlotTier> tiers(sites_.size(), PlotTier::Landmark);
  const Vec3 eye = camera_.eye_position();
  std::vector<PlotStreamRequest> requests;
  for (std::size_t i = 0; i < sites_.size() && i < site_plots_.size() && i < site_models_.size();
       ++i) {
    const SitePlot& sp = site_plots_[i];
    if (!sites_[i].placed || !sp.ok) continue;
    const double dx = 0.5 * (sp.ground.min_x + sp.ground.max_x) - eye.x;
    const double dy = site_models_[i].fit.height_m * 0.5 - eye.y;
    const double dz = 0.5 * (sp.ground.min_z + sp.ground.max_z) - eye.z;
    const double d = std::sqrt(dx * dx + dy * dy + dz * dz);
    tiers[i] = choose_plot_tier(d, sp.radius_m, detail_level_);
    if (tiers[i] == PlotTier::Plot) requests.push_back({i, d, sp.triangles});
  }
  const PlotStreamPlan plan = plan_plot_streaming(std::move(requests));
  for (std::size_t i : plan.demoted) tiers[i] = PlotTier::Landmark;
  if (plan_out) *plan_out = plan;
  return tiers;
}

PlotStreamPlan AtlasSceneViewport::current_plot_stream_plan() const {
  PlotStreamPlan plan;
  plot_frame(&plan);
  return plan;
}

QImage AtlasSceneViewport::billboard_for(const std::filesystem::path& p) {
  if (p.empty()) return {};
  const std::string key = p.string();
  if (auto it = billboard_cache_.find(key); it != billboard_cache_.end()) return it->second;
  QImage img;
  if (img.load(QString::fromStdString(key)) && !img.isNull()) {
    img = img.scaled(384, 384, Qt::KeepAspectRatio, Qt::SmoothTransformation)
              .convertToFormat(QImage::Format_ARGB32_Premultiplied);
  }
  billboard_cache_[key] = img;
  return img;
}

void AtlasSceneViewport::relayout_and_show() {
  refresh_layout();
  keep_walk_eye_clear();
  update_hud_labels();
  update();
}

std::filesystem::path AtlasSceneViewport::effective_repo_root() const {
  if (!repo_root_.empty()) return repo_root_;
  // <repo>/game/data/world_map/world_map.json -> <repo>
  const auto wm = resolve_world_map();
  if (wm.empty()) return {};
  return wm.parent_path().parent_path().parent_path().parent_path();
}

std::shared_ptr<const ab::MeshData> AtlasSceneViewport::mesh_for(const std::filesystem::path& p) {
  if (p.empty()) return nullptr;
  const std::string key = p.string();
  if (auto it = mesh_cache_.find(key); it != mesh_cache_.end()) return it->second;
  auto mesh = std::make_shared<ab::MeshData>();
  std::string err;
  std::shared_ptr<const ab::MeshData> stored;
  if (ab::load_glb_mesh(p, *mesh, &err) && !mesh->empty()) stored = std::move(mesh);
  mesh_cache_[key] = stored;  // failures cached as nullptr: draw the box, do not retry per frame
  return stored;
}

void AtlasSceneViewport::resolve_site_models() {
  site_models_.assign(sites_.size(), SiteModel{});
  site_plots_.assign(sites_.size(), SitePlot{});
  lod_levels_.reset(sites_.size());  // other sites, models or numbers: no level to return from
  lod_rule_ = {};
  mesh_cache_.clear();
  billboard_cache_.clear();
  if (fallback_footprints_.size() != sites_.size()) {
    fallback_footprints_.clear();
    for (const auto& s : sites_) {
      const Footprint k = footprint_for_kind(s.kind);
      fallback_footprints_.push_back(footprint_from_size(k.east_m, k.south_m, k.height_m, s.yaw_deg));
    }
  }
  // Kind-source footprints first; a readable model (or its stats.json) replaces them below.
  for (std::size_t i = 0; i < sites_.size(); ++i) {
    resolve_footprint(sites_[i], FootprintEvidence{}, &fallback_footprints_[i]);
  }
  // Nothing entered yet (shell start-up sets roots before any location): stay lazy.
  if (region_id_.isEmpty()) return;
  ModelRoots roots;
  roots.data_root = data_root_;
  roots.repo_root = effective_repo_root();
  roots.override_root = override_root_;
  lod_rule_ = load_building_lod_rule(atlas_shell::host_repo_root(roots.repo_root));
  if (!lod_rule_.error.empty()) {
    qWarning().noquote() << "atlas scene:"
                         << QString::fromStdString(lod_rule_.file.string() + ": " + lod_rule_.error)
                         << "(using the built-in LOD distances)";
  }
  std::map<std::string, ab::RegionBuildingsCatalog> catalogs;
  const MeshLoader load = [this](const std::filesystem::path& p) { return mesh_for(p); };
  const std::vector<PlotEntry> plots = discover_plots(roots.repo_root, plots_override_root_);
  for (std::size_t i = 0; i < sites_.size(); ++i) {
    BuildingSite& site = sites_[i];
    const std::string region =
        ab::sanitize_slug(site.region_id.empty() ? region_id_.toStdString() : site.region_id);
    if (region.empty() || site.id.empty()) continue;
    auto it = catalogs.find(region);
    if (it == catalogs.end()) {
      it = catalogs
               .emplace(region, ab::discover_region_buildings(region, "", "", "", roots.data_root,
                                                              roots.repo_root, roots.override_root))
               .first;
    }
    site_models_[i] = resolve_site_model(site, region, it->second, roots, load, lod_rule_.rule);
    for (const auto& w : site_models_[i].warnings) {
      qWarning().noquote() << "atlas scene:" << QString::fromStdString(w);
    }
    resolve_footprint(site, site_models_[i].evidence, &fallback_footprints_[i]);
    // The plot for this id: its bounds only (the mesh is streamed in when drawn, see paint).
    if (const PlotEntry* plot = find_plot(plots, site.id)) {
      SitePlot& sp = site_plots_[i];
      sp.has_plot = true;
      sp.entry = *plot;
      const auto mesh = load_mesh_or_null(plot->glb);
      ModelBounds pb;
      if (mesh) {
        pb = {mesh->bounds_min.x, mesh->bounds_min.y, mesh->bounds_min.z,
              mesh->bounds_max.x, mesh->bounds_max.y, mesh->bounds_max.z};
      }
      fit_site_plot(site, site_models_[i].fit, site_models_[i].bounds, site_models_[i].mesh_ok,
                    mesh ? &pb : nullptr, mesh ? mesh->triangle_count() : 0, sp);
    }
  }
}

void AtlasSceneViewport::refresh_layout() {
  resolve_site_models();
  overlaps_ = find_overlaps(sites_);
  // Plot grounds: a separate check against the landmark footprints and the plots kept so far.
  resolve_plot_grounds(sites_, site_plots_);
  for (const auto& sp : site_plots_) {
    for (const auto& w : sp.warnings) qWarning().noquote() << "atlas scene:" << QString::fromStdString(w);
  }
  layout_sites_ = layout_sites(sites_, site_plots_);
  if (!overlaps_.empty()) {
    qWarning().noquote() << "atlas scene:"
                         << QString::fromStdString(describe_overlaps(overlaps_, overlaps_.size()))
                         << "(models drawn 1:1, not scaled)";
  }
  surroundings_ = build_surroundings(layout_or_sites());
  if (surroundings_.empty() && placed_building_count() > 0) {
    qWarning().noquote() << "atlas scene: no free ground for the street corner within reach of"
                         << region_id_ << "(" << u_ << "," << v_ << ")";
  }
  // Reset must return to a framing of the current footprints, not the ones on entering.
  home_framing_ = compute_home_framing();
}

void AtlasSceneViewport::apply_framing(const SceneFraming& framing) {
  camera_.target = {framing.target_x, framing.target_y, framing.target_z};
  camera_.distance = framing.distance;
  camera_.pitch_deg = framing.pitch_deg;
  camera_.yaw_deg = framing.yaw_deg;
}

SceneFraming AtlasSceneViewport::compute_home_framing() const {
  const double aspect = (width() > 1 && height() > 1)
                            ? static_cast<double>(width()) / static_cast<double>(height())
                            : 1.6;
  return frame_scene(layout_or_sites(), surroundings_, camera_.fov_y_deg, aspect);
}

void AtlasSceneViewport::frame_location() {
  home_framing_ = compute_home_framing();
  apply_framing(home_framing_);
  place_walk_eye(nullptr);
}

void AtlasSceneViewport::place_walk_eye(const SceneLocationLink* link) {
  Vec3 spot = walk_start_position(layout_or_sites(), surroundings_);
  if (link && link->has_walk_pos &&
      point_clear_of_sites(link->walk_x, link->walk_z, layout_or_sites())) {
    spot = {link->walk_x, 0.0, link->walk_z};
  }
  camera_.walk_pos = {spot.x, camera_.eye_height, spot.z};
}

void AtlasSceneViewport::keep_walk_eye_clear() {
  if (point_clear_of_sites(camera_.walk_pos.x, camera_.walk_pos.z, layout_or_sites())) return;
  place_walk_eye(nullptr);
}

int AtlasSceneViewport::rejected_model_count() const {
  int n = 0;
  for (std::size_t i = 0; i < site_models_.size() && i < sites_.size(); ++i) {
    if (sites_[i].placed && site_models_[i].rejected) ++n;
  }
  return n;
}

int AtlasSceneViewport::unreadable_model_count() const {
  int n = 0;
  for (std::size_t i = 0; i < site_models_.size() && i < sites_.size(); ++i) {
    if (sites_[i].placed && site_models_[i].unreadable) ++n;
  }
  return n;
}

int AtlasSceneViewport::glb_building_count() const {
  int n = 0;
  for (std::size_t i = 0; i < site_models_.size() && i < sites_.size(); ++i) {
    if (sites_[i].placed && site_models_[i].mesh_ok) ++n;
  }
  return n;
}

std::vector<int> AtlasSceneViewport::current_lod_choices() const {
  std::vector<int> out(sites_.size(), -1);
  const Vec3 eye = camera_.eye_position();
  const LodDescriptor lod = lod_for_level(detail_level_, entry_zoom_, thresholds_);
  for (std::size_t i = 0; i < sites_.size() && i < site_models_.size(); ++i) {
    const SiteModel& sm = site_models_[i];
    if (!sites_[i].placed || !sm.mesh_ok) continue;
    const double dx = sites_[i].east_m - eye.x;
    const double dy = sm.fit.height_m * 0.5 - eye.y;
    const double dz = sites_[i].south_m - eye.z;
    out[i] = lod_levels_.choose(lod_rule_.rule, i, std::sqrt(dx * dx + dy * dy + dz * dz),
                                sm.fit.radius_m, lod.building_lod, sm.lods);
  }
  return out;
}

int AtlasSceneViewport::current_lod_for(const std::string& site_id) const {
  const auto choices = current_lod_choices();
  for (std::size_t i = 0; i < sites_.size(); ++i) {
    if (sites_[i].id == site_id) return choices[i];
  }
  return -1;
}

void AtlasSceneViewport::set_detail_level(AtlasZoomLevel level) {
  detail_level_ = level;
  rebuild_breadcrumbs();  // the highlighted crumb follows the level (Street / Scene)
  update_hud_labels();
  update();
}

std::filesystem::path AtlasSceneViewport::resolve_world_map() const {
  if (!world_map_path_.empty()) return world_map_path_;
  const auto rel = std::filesystem::path("game") / "data" / "world_map" / "world_map.json";
  std::error_code ec;
  if (!repo_root_.empty() && std::filesystem::is_regular_file(repo_root_ / rel, ec)) {
    return repo_root_ / rel;
  }
  if (const char* env = std::getenv("ROGUE_PLAY_REPO"); env && env[0] != '\0') {
    const auto p = std::filesystem::path(env) / rel;
    if (std::filesystem::is_regular_file(p, ec)) return p;
  }
  auto cwd = std::filesystem::current_path(ec);
  for (int i = 0; i < 8 && !cwd.empty(); ++i) {
    if (std::filesystem::is_regular_file(cwd / rel, ec)) return cwd / rel;
    cwd = cwd.parent_path();
  }
  return {};
}

void AtlasSceneViewport::reload_placements() {
  if (!sites_overridden_) {
    sites_.clear();
    fallback_footprints_.clear();  // kind table for the freshly loaded sites
    const auto wm = resolve_world_map();
    if (!wm.empty()) load_world_map_sites(wm, region_id_.toStdString(), sites_);
  }
  place_buildings(sites_, u_, v_);
  prune_selection_and_hover();
  refresh_layout();
  update_focus_controls();
}

}  // namespace rp::dashboard::atlas_scene
