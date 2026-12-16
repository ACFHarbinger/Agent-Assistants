// AtlasSceneViewport::paintEvent: surroundings, buildings, highlights and labels.
#include "scene_viewport.hpp"

#include <QFontMetrics>
#include <QLabel>
#include <QPainter>
#include <QPen>
#include <QPolygonF>

#include <algorithm>
#include <cmath>
#include <limits>

#include "scene_viewport_paint_detail.hpp"

namespace rp::dashboard::atlas_scene {

namespace {

using namespace detail_scene_viewport_paint;

}  // namespace

void AtlasSceneViewport::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);

  const double w = static_cast<double>(width());
  const double h = static_cast<double>(height());
  if (w <= 1.0 || h <= 1.0) return;
  const double focal = (h * 0.5) / std::tan((camera_.fov_y_deg * 0.5) * (3.141592653589793 / 180.0));

  paint_backdrop(p, w, h, focal);

  auto draw_line = [&](const Vec3& a, const Vec3& b, const QPen& pen) {
    ProjectedPoint pa;
    ProjectedPoint pb;
    if (camera_.project_segment(a, b, w, h, pa, pb)) {
      p.setPen(pen);
      p.drawLine(QPointF(pa.x, pa.y), QPointF(pb.x, pb.y));
    }
  };

  const LodDescriptor lod = lod_for_level(detail_level_, entry_zoom_, thresholds_);

  // A quad that crosses the near plane is clipped in 3D first: project() has no screen
  // position for a point behind the eye, and using one smeared the street-corner pad and
  // paths across the view when the eye stood on or over them (Walk on the pad, far entries).
  const Vec3 clip_eye = camera_.eye_position();
  const Vec3 clip_fwd = camera_.forward_vector();
  const double clip_near = camera_.near_plane + 1e-3;
  auto fill_quad = [&](const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d, const QColor& col,
                       QRectF* bounds_acc = nullptr) {
    const Vec3 in[4] = {a, b, c, d};
    double dist[4];
    bool any_in = false;
    bool all_in = true;
    for (int k = 0; k < 4; ++k) {
      dist[k] = (in[k].x - clip_eye.x) * clip_fwd.x + (in[k].y - clip_eye.y) * clip_fwd.y +
                (in[k].z - clip_eye.z) * clip_fwd.z - clip_near;
      any_in = any_in || dist[k] >= 0.0;
      all_in = all_in && dist[k] >= 0.0;
    }
    if (!any_in) return;
    QPolygonF poly;
    auto emit_pt = [&](const Vec3& v) {
      const ProjectedPoint pp = camera_.project(v, w, h);
      poly << QPointF(pp.x, pp.y);
    };
    for (int k = 0; k < 4; ++k) {
      const int n = (k + 1) % 4;
      if (dist[k] >= 0.0) emit_pt(in[k]);
      if (!all_in && (dist[k] >= 0.0) != (dist[n] >= 0.0)) {
        const double t = dist[k] / (dist[k] - dist[n]);
        emit_pt({in[k].x + (in[n].x - in[k].x) * t, in[k].y + (in[n].y - in[k].y) * t,
                 in[k].z + (in[n].z - in[k].z) * t});
      }
    }
    if (poly.size() < 3) return;
    p.setBrush(col);
    p.setPen(QPen(col.darker(130), 1.0));
    p.drawPolygon(poly);
    if (bounds_acc) merge_rect(*bounds_acc, poly.boundingRect());
  };

  // Box of size bw (local X) × bh × bd (local Z) on the ground at (cx, cz), turned by yaw_deg
  // with the BuildingSite convention (yaw 90 lays the local Z / depth axis along +X).
  auto draw_box = [&](double cx, double y0, double cz, double bw, double bh, double bd,
                      const QColor& col, double yaw_deg, QRectF* bounds_acc = nullptr) {
    const double yr = yaw_deg * (kPi / 180.0);
    const double cy = std::cos(yr), sy = std::sin(yr);
    auto at = [&](double lx, double y, double lz) {
      return Vec3{cx + cy * lx + sy * lz, y, cz - sy * lx + cy * lz};
    };
    const double hx = bw * 0.5, hz = bd * 0.5;
    const double y1 = y0 + bh;
    struct Face {
      Vec3 a, b, c, d;
      double depth;
    };
    std::vector<Face> faces = {
        {at(-hx, y0, hz), at(hx, y0, hz), at(hx, y1, hz), at(-hx, y1, hz), 0.0},
        {at(hx, y0, -hz), at(-hx, y0, -hz), at(-hx, y1, -hz), at(hx, y1, -hz), 0.0},
        {at(hx, y0, hz), at(hx, y0, -hz), at(hx, y1, -hz), at(hx, y1, hz), 0.0},
        {at(-hx, y0, -hz), at(-hx, y0, hz), at(-hx, y1, hz), at(-hx, y1, -hz), 0.0},
        {at(-hx, y1, hz), at(hx, y1, hz), at(hx, y1, -hz), at(-hx, y1, -hz), 0.0},
    };
    const Vec3 eye = camera_.eye_position();
    for (auto& f : faces) {
      const double mx = (f.a.x + f.c.x) * 0.5;
      const double my = (f.a.y + f.c.y) * 0.5;
      const double mz = (f.a.z + f.c.z) * 0.5;
      f.depth = std::hypot(mx - eye.x, my - eye.y, mz - eye.z);
    }
    std::sort(faces.begin(), faces.end(),
              [](const Face& a, const Face& b) { return a.depth > b.depth; });
    int i = 0;
    for (const auto& f : faces) {
      const int shade = 100 + std::min(40, i * 8);
      fill_quad(f.a, f.b, f.c, f.d, col.lighter(shade), bounds_acc);
      ++i;
    }
  };

  // Ground layer: the pad and paths lie flat on the street, under everything that stands.
  if (lod.show_surroundings) {
    for (const auto& piece : surroundings_) {
      if (piece.kind != SurroundingKind::Ground && piece.kind != SurroundingKind::Path) continue;
      draw_box(piece.x, piece.y, piece.z, piece.w, piece.h, piece.d, surrounding_color(piece.kind),
               piece.yaw_deg);
    }
  }

  last_frame_triangles_ = 0;
  building_hits_.clear();
  const Vec3 eye = camera_.eye_position();

  // Standing objects (buildings, lamp, crates, curb, pavement, drain) in one painter's order
  // from their ground boxes, so a prop in front of a wall is drawn over the wall.
  PlotStreamPlan plot_plan;
  const std::vector<PlotTier> plot_tiers = plot_frame(&plot_plan);
  struct Solid {
    bool building = false;
    std::size_t index = 0;
  };
  std::vector<Solid> solids;
  std::vector<Aabb2> solid_boxes;
  if (lod.show_buildings) {
    for (std::size_t i = 0; i < sites_.size(); ++i) {
      if (!sites_[i].placed) continue;
      solids.push_back({true, i});
      // A site drawn as its plot (or billboard) sorts by its plot ground.
      solid_boxes.push_back(plot_tiers[i] != PlotTier::Landmark ? site_plots_[i].ground
                                                                : site_aabb(sites_[i]));
    }
  }
  if (lod.show_surroundings) {
    for (std::size_t k = 0; k < surroundings_.size(); ++k) {
      const SurroundingPiece& piece = surroundings_[k];
      if (piece.kind == SurroundingKind::Ground || piece.kind == SurroundingKind::Path) continue;
      Aabb2 box = piece_aabb(piece);
      if (piece.kind == SurroundingKind::Lamp) {  // the head is wider than the post
        box = {std::min(box.min_x, piece.x - 0.14), std::min(box.min_z, piece.z - 0.14),
               std::max(box.max_x, piece.x + 0.14), std::max(box.max_z, piece.z + 0.14)};
      }
      solids.push_back({false, k});
      solid_boxes.push_back(box);
    }
  }
  const std::vector<std::size_t> order = painter_order(solid_boxes, eye.x, eye.z);
  const std::vector<int> lod_choice = current_lod_choices();

  // Per-frame camera basis so the inner triangle loop does no trig.
  const Vec3 fwd_v = camera_.forward_vector();
  const Vec3 right_v = camera_.right_vector();
  const Vec3 up_v = camera_.up_vector();
  const double near_z = camera_.near_plane;

  struct ScreenTri {
    QPointF pts[3];
    double depth;
    QColor col;
  };
  std::vector<ScreenTri> tris;

  // Draws one GLB building; false when its mesh is unavailable (caller draws the box).
  auto draw_mesh = [&](const std::shared_ptr<const ab::MeshData>& mesh,
                       const ModelPlacement& place, QRectF& out_bounds,
                       int& out_mesh_tris) -> bool {
    if (!mesh) return false;
    const bool eye_above_ground = eye.y > 0.0;
    const std::size_t ntri = mesh->tri_material.size();
    out_mesh_tris = static_cast<int>(ntri);
    tris.clear();
    tris.reserve(ntri);
    double min_x = std::numeric_limits<double>::infinity();
    double min_y = std::numeric_limits<double>::infinity();
    double max_x = -std::numeric_limits<double>::infinity();
    double max_y = -std::numeric_limits<double>::infinity();
    const float* pos = mesh->positions.data();
    for (std::size_t t = 0; t < ntri; ++t) {
      double wx[3], wy[3], wz[3];
      for (int k = 0; k < 3; ++k) {
        const float* v = pos + t * 9 + static_cast<std::size_t>(k) * 3;
        const Vec3 w = place.apply(v[0], v[1], v[2]);
        wx[k] = w.x;
        wy[k] = w.y;
        wz[k] = w.z;
      }
      // Wholly below the street (a sunk rock skirt's underside): hidden by the ground.
      if (eye_above_ground && wy[0] < -0.02 && wy[1] < -0.02 && wy[2] < -0.02) continue;
      const double ux = wx[1] - wx[0], uy = wy[1] - wy[0], uz = wz[1] - wz[0];
      const double vx = wx[2] - wx[0], vy = wy[2] - wy[0], vz = wz[2] - wz[0];
      double nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
      const double nl = std::sqrt(nx * nx + ny * ny + nz * nz);
      if (nl < 1e-12) continue;
      nx /= nl;
      ny /= nl;
      nz /= nl;
      const ab::MeshMaterial& mat = mesh->materials[std::min<std::size_t>(
          mesh->tri_material[t], mesh->materials.size() - 1)];
      const double facing = nx * (eye.x - wx[0]) + ny * (eye.y - wy[0]) + nz * (eye.z - wz[0]);
      if (facing <= 0.0) {
        if (!mat.double_sided) continue;
        nx = -nx;
        ny = -ny;
        nz = -nz;
      }
      ScreenTri st;
      double zsum = 0.0;
      double zmax = 0.0;
      bool ok = true;
      for (int k = 0; k < 3 && ok; ++k) {
        const double rx = wx[k] - eye.x, ry = wy[k] - eye.y, rz = wz[k] - eye.z;
        const double z = rx * fwd_v.x + ry * fwd_v.y + rz * fwd_v.z;
        if (z <= near_z) {
          ok = false;
          break;
        }
        const double sx_ = rx * right_v.x + ry * right_v.y + rz * right_v.z;
        const double sy_ = rx * up_v.x + ry * up_v.y + rz * up_v.z;
        st.pts[k] = QPointF(w * 0.5 + (sx_ / z) * focal, h * 0.5 - (sy_ / z) * focal);
        zsum += z;
        zmax = std::max(zmax, z);
      }
      if (!ok) continue;
      for (int k = 0; k < 3; ++k) {
        min_x = std::min(min_x, st.pts[k].x());
        min_y = std::min(min_y, st.pts[k].y());
        max_x = std::max(max_x, st.pts[k].x());
        max_y = std::max(max_y, st.pts[k].y());
      }
      // Sort key = farthest vertex: a big wall triangle sorts behind the small door and
      // window panels set just in front of it (a centroid key gets that wrong).
      st.depth = zmax;
      st.col = shade_dusk(mat, nx, ny, nz, zsum / 3.0);
      tris.push_back(st);
    }
    std::sort(tris.begin(), tris.end(),
              [](const ScreenTri& a, const ScreenTri& b) { return a.depth > b.depth; });
    for (const ScreenTri& st : tris) {
      // A hairline in the fill colour hides anti-aliasing seams between neighbours.
      p.setPen(QPen(st.col, 0.7));
      p.setBrush(st.col);
      p.drawConvexPolygon(st.pts, 3);
    }
    if (!tris.empty()) {
      out_bounds = QRectF(QPointF(min_x, min_y), QPointF(max_x, max_y)).normalized();
    }
    last_frame_triangles_ += static_cast<int>(tris.size());
    return true;
  };

  // Draws one GLB building; false when its mesh is unavailable (caller draws the box).
  auto draw_glb = [&](const BuildingSite& site, const SiteModel& sm, int level,
                      QRectF& out_bounds, int& out_mesh_tris) -> bool {
    if (level < 0 || !sm.mesh_ok) return false;
    // Same transform for every LOD (they share the model origin), 1:1 metres.
    return draw_mesh(mesh_for(sm.lods.levels[level]), model_placement(site, sm.fit), out_bounds,
                     out_mesh_tris);
  };
  // The plot shares its landmark's model origin: drawn through the landmark's fit, 1:1.
  auto draw_plot = [&](const BuildingSite& site, const SiteModel& sm, const SitePlot& sp,
                       QRectF& out_bounds, int& out_mesh_tris) -> bool {
    return draw_mesh(mesh_for(sp.entry.glb), model_placement(site, sm.fit), out_bounds,
                     out_mesh_tris);
  };
  // The plot PNG, centred on the plot ground a third of the way up, one plot diagonal wide.
  auto draw_billboard = [&](const SiteModel& sm, const SitePlot& sp, QRectF& out_bounds) -> bool {
    const QImage img = billboard_for(sp.entry.png);
    if (img.isNull()) return false;
    const double rx = 0.5 * (sp.ground.min_x + sp.ground.max_x) - eye.x;
    const double ry = sm.fit.height_m * 0.35 - eye.y;
    const double rz = 0.5 * (sp.ground.min_z + sp.ground.max_z) - eye.z;
    const double z = rx * fwd_v.x + ry * fwd_v.y + rz * fwd_v.z;
    if (z <= near_z) return false;
    const double sx_ = rx * right_v.x + ry * right_v.y + rz * right_v.z;
    const double sy_ = rx * up_v.x + ry * up_v.y + rz * up_v.z;
    const QPointF ctr(w * 0.5 + (sx_ / z) * focal, h * 0.5 - (sy_ / z) * focal);
    const double side = 2.0 * sp.radius_m / z * focal;
    out_bounds = QRectF(ctr.x() - side * 0.5, ctr.y() - side * 0.5, side, side);
    p.drawImage(out_bounds, img);
    return true;
  };

  // Building labels go on top of everything, after the geometry.
  struct Label {
    Vec3 at;
    QString text;
    QColor col;
    std::size_t site = 0;
  };
  std::vector<Label> labels;
  const QRectF viewport_rect(0.0, 0.0, w, h);

  for (const std::size_t oi : order) {
    const Solid& solid = solids[oi];
    if (!solid.building) {
      const SurroundingPiece& piece = surroundings_[solid.index];
      draw_box(piece.x, piece.y, piece.z, piece.w, piece.h, piece.d, surrounding_color(piece.kind),
               piece.yaw_deg);
      if (piece.kind == SurroundingKind::Lamp) {
        draw_box(piece.x, piece.y + piece.h, piece.z, 0.28, 0.22, 0.28, QColor(220, 140, 48),
                 piece.yaw_deg);
      }
      continue;
    }
    const std::size_t si = solid.index;
    const BuildingSite* s = &sites_[si];
    QRectF screen_bounds;
    int mesh_tris = 0;
    const PlotTier tier = si < plot_tiers.size() ? plot_tiers[si] : PlotTier::Landmark;
    if (tier == PlotTier::Plot &&
        draw_plot(*s, site_models_[si], site_plots_[si], screen_bounds, mesh_tris)) {
      const QRectF clipped = screen_bounds.intersected(viewport_rect);
      if (!clipped.isEmpty()) building_hits_.push_back({si, clipped, 0, mesh_tris});
      labels.push_back({{s->east_m, site_models_[si].fit.height_m + 0.6, s->south_m},
                        QString::fromStdString(s->title), QColor(238, 226, 210), si});
      continue;
    }
    if (tier == PlotTier::Billboard &&
        draw_billboard(site_models_[si], site_plots_[si], screen_bounds)) {
      const QRectF clipped = screen_bounds.intersected(viewport_rect);
      if (!clipped.isEmpty()) building_hits_.push_back({si, clipped, 2, 0});
      continue;
    }
    if (si < site_models_.size() &&
        draw_glb(*s, site_models_[si], lod_choice[si], screen_bounds, mesh_tris)) {
      const QRectF clipped = screen_bounds.intersected(viewport_rect);
      if (!clipped.isEmpty()) {
        building_hits_.push_back({si, clipped, lod_choice[si], mesh_tris});
      }
      labels.push_back({{s->east_m, site_models_[si].fit.height_m + 0.6, s->south_m},
                        QString::fromStdString(s->title), QColor(238, 226, 210), si});
      continue;
    }
    // Box fallback (no readable GLB): walls inset, roof eaves at the footprint edge, so the
    // box stays inside the same footprint the overlap check and the props use.
    const QColor stone = kind_masonry(s->kind);
    const double wall_h = s->footprint.height_m * 0.72;
    const double wall_x = s->footprint.east_m * 0.94;
    const double wall_z = s->footprint.south_m * 0.94;
    draw_box(s->east_m, 0.0, s->south_m, wall_x, wall_h, wall_z, stone, 0.0, &screen_bounds);
    if (lod.building_lod <= 1) {
      const QColor slate(28, 36, 48);
      draw_box(s->east_m, wall_h, s->south_m, s->footprint.east_m, s->footprint.height_m * 0.28,
               s->footprint.south_m, slate, 0.0, &screen_bounds);
    }
    if (lod.building_lod == 0) {
      const double zf = s->south_m + wall_z * 0.5 + 0.04;
      draw_box(s->east_m - wall_x * 0.22, 0.25, zf, 1.4, 2.4, 0.12, QColor(72, 42, 22), 0.0,
               &screen_bounds);
      draw_box(s->east_m + wall_x * 0.18, 1.15, zf, 1.1, 1.5, 0.10, QColor(210, 96, 32), 0.0,
               &screen_bounds);
      draw_box(s->east_m + wall_x * 0.18, 4.05, zf, 1.1, 1.5, 0.10, QColor(122, 48, 18), 0.0,
               &screen_bounds);
    }
    const QRectF clipped = screen_bounds.intersected(viewport_rect);
    if (!clipped.isEmpty()) {
      building_hits_.push_back({si, clipped, -1, 0});
    }
    labels.push_back({{s->east_m, s->footprint.height_m + 0.6, s->south_m},
                      QString::fromStdString(s->title), QColor(226, 232, 240), si});
  }

  // Streaming: only the plots in this frame's plan stay resident; the rest are dropped and
  // read again when they come back into the plan.
  for (std::size_t i = 0; i < site_plots_.size(); ++i) {
    if (!site_plots_[i].has_plot) continue;
    if (std::find(plot_plan.full.begin(), plot_plan.full.end(), i) != plot_plan.full.end()) continue;
    mesh_cache_.erase(site_plots_[i].entry.glb.string());
  }

  // Hover & selection highlights (ground footprint halo + crisp 2D corner brackets).
  auto draw_building_highlight = [&](const BuildingScreenHit& hit, bool selected) {
    const BuildingSite& s = sites_[hit.site_index];
    const Aabb2 box = site_aabb(s);
    const double pad = selected ? 0.35 : 0.25;
    const double hy = 0.08;
    const Vec3 c0{box.min_x - pad, hy, box.min_z - pad};
    const Vec3 c1{box.max_x + pad, hy, box.min_z - pad};
    const Vec3 c2{box.max_x + pad, hy, box.max_z + pad};
    const Vec3 c3{box.min_x - pad, hy, box.max_z + pad};
    if (selected) {
      const QPen glow_pen(QColor(229, 178, 84, 110), 5.0);
      draw_line(c0, c1, glow_pen);
      draw_line(c1, c2, glow_pen);
      draw_line(c2, c3, glow_pen);
      draw_line(c3, c0, glow_pen);
      const QPen gold_pen(QColor(246, 211, 123, 240), 2.2);
      draw_line(c0, c1, gold_pen);
      draw_line(c1, c2, gold_pen);
      draw_line(c2, c3, gold_pen);
      draw_line(c3, c0, gold_pen);
    } else {
      const QPen hover_pen(QColor(240, 226, 208, 190), 1.8);
      draw_line(c0, c1, hover_pen);
      draw_line(c1, c2, hover_pen);
      draw_line(c2, c3, hover_pen);
      draw_line(c3, c0, hover_pen);
    }
    const QRectF r = hit.rect.adjusted(-3.0, -3.0, 3.0, 3.0).intersected(viewport_rect.adjusted(4, 4, -4, -4));
    if (r.width() >= 12.0 && r.height() >= 12.0) {
      const double arm = std::clamp(std::min(r.width(), r.height()) * 0.16, 8.0, 18.0);
      p.save();
      p.setBrush(Qt::NoBrush);
      p.setPen(selected ? QPen(QColor(246, 211, 123, 235), 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin)
                        : QPen(QColor(229, 178, 84, 185), 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      // Top-left, top-right, bottom-right, bottom-left corner brackets.
      p.drawLine(QPointF(r.left(), r.top() + arm), QPointF(r.left(), r.top()));
      p.drawLine(QPointF(r.left(), r.top()), QPointF(r.left() + arm, r.top()));
      p.drawLine(QPointF(r.right() - arm, r.top()), QPointF(r.right(), r.top()));
      p.drawLine(QPointF(r.right(), r.top()), QPointF(r.right(), r.top() + arm));
      p.drawLine(QPointF(r.right(), r.bottom() - arm), QPointF(r.right(), r.bottom()));
      p.drawLine(QPointF(r.right(), r.bottom()), QPointF(r.right() - arm, r.bottom()));
      p.drawLine(QPointF(r.left() + arm, r.bottom()), QPointF(r.left(), r.bottom()));
      p.drawLine(QPointF(r.left(), r.bottom()), QPointF(r.left(), r.bottom() - arm));
      p.restore();
    }
  };

  const std::string sel_std = selected_site_id_.toStdString();
  const std::string hov_std = hovered_site_id_.toStdString();
  for (const auto& hit : building_hits_) {
    const std::string& sid = sites_[hit.site_index].id;
    if (!hov_std.empty() && sid == hov_std && sid != sel_std) {
      draw_building_highlight(hit, false);
    }
  }
  for (const auto& hit : building_hits_) {
    const std::string& sid = sites_[hit.site_index].id;
    if (!sel_std.empty() && sid == sel_std) {
      draw_building_highlight(hit, true);
    }
  }

  const Vec3 label_eye = camera_.eye_position();
  for (const Label& label : labels) {
    const ProjectedPoint at = camera_.project(label.at, w, h);
    if (!at.visible) continue;
    // No depth buffer: a roof label behind a nearer building would print on its facade.
    if (point_hidden_by_sites(label_eye, label.at, sites_, label.site)) continue;
    const std::string& sid = sites_[label.site].id;
    const bool is_selected = !sel_std.empty() && sid == sel_std;
    const bool is_hovered = !hov_std.empty() && sid == hov_std;
    if (is_selected || is_hovered) {
      p.save();
      QFont f = p.font();
      f.setPointSize(9);
      f.setWeight(is_selected ? QFont::DemiBold : QFont::Medium);
      p.setFont(f);
      const QFontMetrics fm(f);
      const double tw = static_cast<double>(fm.horizontalAdvance(label.text));
      const double th = static_cast<double>(fm.height());
      const QRectF pill(at.x - tw * 0.5 - 7.0, at.y - th - 4.0, tw + 14.0, th + 6.0);
      p.setBrush(is_selected ? QColor(36, 24, 15, 228) : QColor(24, 17, 13, 210));
      p.setPen(QPen(is_selected ? QColor(229, 178, 84, 240) : QColor(140, 106, 74, 210),
                    is_selected ? 1.3 : 1.0));
      p.drawRoundedRect(pill, 5.0, 5.0);
      p.setPen(is_selected ? QColor(251, 226, 161) : QColor(248, 236, 220));
      p.drawText(pill, Qt::AlignCenter, label.text);
      p.restore();
    } else {
      p.setPen(QColor(16, 11, 8, 175));
      p.drawText(QPointF(at.x - 39.0, at.y + 1.0), label.text);
      p.setPen(label.col);
      p.drawText(QPointF(at.x - 40.0, at.y), label.text);
    }
  }

  paint_compass_pill(p, w);
  paint_hover_pill(p, w, h);
}

}  // namespace rp::dashboard::atlas_scene
