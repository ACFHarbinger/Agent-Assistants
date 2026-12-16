#include "atlas_model.hpp"

#include "atlas_model_detail.hpp"

#include <algorithm>
#include <cmath>

namespace rp::dashboard::atlas {

namespace {

constexpr double kPi = 3.14159265358979323846;

}  // namespace

// ---------------------------------------------------------------------------
// 3. View transform, coordinate math & animation interpolation
// ---------------------------------------------------------------------------

bool Rect2D::intersects(const Rect2D& other) const {
  if (empty() || other.empty()) return false;
  return left() < other.right() && right() > other.left() &&
         top() < other.bottom() && bottom() > other.top();
}

bool Rect2D::contains(double px, double py) const {
  return px >= left() && px <= right() && py >= top() && py <= bottom();
}

Rect2D Rect2D::expanded(double pad) const {
  return Rect2D{x - pad, y - pad, w + 2.0 * pad, h + 2.0 * pad};
}

Rect2D Rect2D::united(const Rect2D& other) const {
  if (empty()) return other;
  if (other.empty()) return *this;
  const double l = std::min(left(), other.left());
  const double t = std::min(top(), other.top());
  const double r = std::max(right(), other.right());
  const double b = std::max(bottom(), other.bottom());
  return Rect2D{l, t, r - l, b - t};
}

double clamp_zoom(double zoom) {
  if (!std::isfinite(zoom)) return 1.0;
  return std::clamp(zoom, kMinZoom, kMaxZoom);
}

MapView fit_view(double viewport_w, double viewport_h, int plate_w, int plate_h,
                 double margin_px) {
  MapView v;
  if (viewport_w <= 0.0 || viewport_h <= 0.0 || plate_w <= 0 || plate_h <= 0) {
    return v;
  }
  const double avail_w = std::max(1.0, viewport_w - 2.0 * margin_px);
  const double avail_h = std::max(1.0, viewport_h - 2.0 * margin_px);
  const double scale = std::min(avail_w / static_cast<double>(plate_w),
                                avail_h / static_cast<double>(plate_h));
  v.zoom = clamp_zoom(scale);
  v.pan_x = (viewport_w - static_cast<double>(plate_w) * v.zoom) * 0.5;
  v.pan_y = (viewport_h - static_cast<double>(plate_h) * v.zoom) * 0.5;
  return v;
}

MapView zoom_at(const MapView& view, double factor, double anchor_sx, double anchor_sy) {
  if (!std::isfinite(factor) || factor <= 0.0) return view;
  const double old_z = clamp_zoom(view.zoom);
  const double new_z = clamp_zoom(old_z * factor);
  const double ratio = new_z / old_z;
  MapView out;
  out.zoom = new_z;
  out.pan_x = anchor_sx - (anchor_sx - view.pan_x) * ratio;
  out.pan_y = anchor_sy - (anchor_sy - view.pan_y) * ratio;
  return out;
}

MapView pan_by(const MapView& view, double dx, double dy) {
  return MapView{view.zoom, view.pan_x + dx, view.pan_y + dy};
}

MapView focus_uv(double viewport_w, double viewport_h, int plate_w, int plate_h,
                 double u, double v, double target_zoom) {
  MapView out;
  out.zoom = clamp_zoom(target_zoom);
  const Point2D pt = uv_to_plate(u, v, plate_w, plate_h);
  out.pan_x = viewport_w * 0.5 - pt.x * out.zoom;
  out.pan_y = viewport_h * 0.5 - pt.y * out.zoom;
  return out;
}

Point2D uv_to_plate(double u, double v, int plate_w, int plate_h) {
  return Point2D{u * static_cast<double>(plate_w), v * static_cast<double>(plate_h)};
}

Point2D plate_to_uv(double px, double py, int plate_w, int plate_h) {
  if (plate_w <= 0 || plate_h <= 0) return Point2D{0.0, 0.0};
  return Point2D{px / static_cast<double>(plate_w), py / static_cast<double>(plate_h)};
}

Point2D uv_to_screen(const MapView& view, double u, double v, int plate_w, int plate_h) {
  const Point2D pt = uv_to_plate(u, v, plate_w, plate_h);
  return Point2D{view.pan_x + pt.x * view.zoom, view.pan_y + pt.y * view.zoom};
}

Point2D screen_to_uv(const MapView& view, double sx, double sy, int plate_w, int plate_h) {
  if (plate_w <= 0 || plate_h <= 0 || view.zoom <= 0.0) return Point2D{0.0, 0.0};
  const double px = (sx - view.pan_x) / view.zoom;
  const double py = (sy - view.pan_y) / view.zoom;
  return plate_to_uv(px, py, plate_w, plate_h);
}

double ease_out_cubic(double t) {
  const double c = std::clamp(t, 0.0, 1.0);
  const double inv = 1.0 - c;
  return 1.0 - inv * inv * inv;
}

double ease_in_out_sine(double t) {
  const double c = std::clamp(t, 0.0, 1.0);
  return 0.5 - 0.5 * std::cos(kPi * c);
}

Point2D interpolate_point(Point2D from, Point2D to, double t_eased) {
  const double c = std::clamp(t_eased, 0.0, 1.0);
  return Point2D{from.x + (to.x - from.x) * c, from.y + (to.y - from.y) * c};
}

MapView interpolate_map_view(const MapView& from, const MapView& to,
                             double viewport_w, double viewport_h,
                             int plate_w, int plate_h, double t_eased) {
  const double c = std::clamp(t_eased, 0.0, 1.0);
  if (c <= 0.0) return from;
  if (c >= 1.0) return to;

  const double z0 = clamp_zoom(from.zoom);
  const double z1 = clamp_zoom(to.zoom);
  const double z = clamp_zoom(std::exp(std::log(z0) + (std::log(z1) - std::log(z0)) * c));

  if (viewport_w <= 0.0 || viewport_h <= 0.0 || plate_w <= 0 || plate_h <= 0) {
    return MapView{z, from.pan_x + (to.pan_x - from.pan_x) * c,
                   from.pan_y + (to.pan_y - from.pan_y) * c};
  }

  // Interpolate viewport center in plate-UV space for straight visual fly-to paths.
  const Point2D c0 = screen_to_uv(from, viewport_w * 0.5, viewport_h * 0.5, plate_w, plate_h);
  const Point2D c1 = screen_to_uv(to, viewport_w * 0.5, viewport_h * 0.5, plate_w, plate_h);
  const Point2D cm = interpolate_point(c0, c1, c);
  return focus_uv(viewport_w, viewport_h, plate_w, plate_h, cm.x, cm.y, z);
}

// ---------------------------------------------------------------------------
// 4. Region art layering rules (U0 §5) & Pin pip sizing (U0 §3.2)
// ---------------------------------------------------------------------------

RegionArtStyle compute_region_art_style(PlacementConfidence placement,
                                        CoordConfidence coord,
                                        double zoom,
                                        double user_opacity,
                                        bool nudge_mode) {
  RegionArtStyle s;
  if (placement == PlacementConfidence::Open) {
    // Roadmap Rule 5 / U0 §5.2: never invent region art for open/untyped slots.
    s.allowed = false;
    s.effective_opacity = 0.0;
    s.desaturation = 0.0;
    return s;
  }

  s.allowed = true;
  double base_max = 0.85;
  if (placement == PlacementConfidence::Inferred) {
    // U0 §5.2: Inferred regions desaturated 55% and capped at 55% opacity.
    base_max = 0.55;
    s.desaturation = 0.55;
  } else if (coord == CoordConfidence::Drafted || coord == CoordConfidence::Unknown) {
    base_max = 0.80;
    s.desaturation = 0.0;
  }

  // Zoom-band fade: subtle at 1x world view, peak at 2x regional, soft 35% at 4x / nudge mode
  // so exact coastline pixels remain sharp while inspecting or nudging coordinates.
  double zoom_factor = 1.0;
  if (nudge_mode) {
    zoom_factor = 0.35 / std::max(0.35, base_max);
  } else if (zoom <= 1.2) {
    zoom_factor = 0.78;  // ~65% on Overseer reviewed, ~43% on Inferred
  } else if (zoom >= 3.0) {
    const double t = std::clamp((zoom - 3.0) / 1.0, 0.0, 1.0);
    const double local_target = 0.35 / std::max(0.35, base_max);
    zoom_factor = 1.0 + (local_target - 1.0) * t;
  }

  // User slider is [0..1] with 0.80 default representing 1.0x nominal spec opacity.
  const double user_scale = std::clamp(user_opacity, 0.0, 1.0) / 0.80;
  double eff = base_max * zoom_factor * user_scale;
  // Never exceed the state's hard ceiling (especially Inferred's 55% cap).
  const double hard_cap = (placement == PlacementConfidence::Inferred) ? 0.55 : 0.92;
  s.effective_opacity = std::clamp(eff, 0.0, hard_cap);
  return s;
}

int max_pin_portrait_pips(double zoom) {
  return (zoom >= 1.6) ? 3 : 1;
}

double pin_medallion_radius(double zoom) {
  if (zoom >= 1.8) return 20.0;  // 40-44 px diameter at 2x-4x
  return 16.0;                   // 32-34 px diameter at 1x
}

BuildingLayerStyle compute_building_layer_style(PlacementConfidence placement,
                                                CoordConfidence /*coord*/,
                                                double zoom,
                                                bool nudge_mode) {
  BuildingLayerStyle s;
  if (!std::isfinite(zoom) || zoom < kBuildingZoomFadeStart) {
    return s;
  }

  const double denom = std::max(1e-6, kBuildingZoomFadeFull - kBuildingZoomFadeStart);
  const double raw_t = std::clamp((zoom - kBuildingZoomFadeStart) / denom, 0.0, 1.0);
  const double fade_alpha = ease_out_cubic(raw_t);

  s.visible = true;
  double base_cap = 1.0;
  if (placement == PlacementConfidence::Open) {
    // Roadmap Rule 5: never show invented sprite art for Open slots.
    s.sprite_allowed = false;
    s.desaturation = 0.0;
    base_cap = 0.85;
  } else if (placement == PlacementConfidence::Inferred) {
    // U0 §5.2 parity: inferred architecture desaturated 55% and capped below full opacity.
    s.sprite_allowed = true;
    s.desaturation = 0.55;
    base_cap = 0.78;
  } else {
    s.sprite_allowed = true;
    s.desaturation = 0.0;
    base_cap = 1.0;
  }

  const double nudge_scale = nudge_mode ? 0.72 : 1.0;
  s.effective_opacity = std::clamp(fade_alpha * base_cap * nudge_scale, 0.0, base_cap);
  // Scales smoothly: ~32 px at 1.8x (clearly readable), ~38 px at 2.5x, ~52 px at 4x.
  s.marker_size_px = std::clamp(30.0 + (zoom - kBuildingZoomFadeStart) * 9.0, 28.0, 52.0);
  return s;
}

std::string building_override_key(std::string_view region_id, std::string_view building_id) {
  std::string out;
  out.reserve(region_id.size() + 1 + building_id.size());
  out.append(region_id);
  out.push_back('/');
  out.append(building_id);
  return out;
}

std::vector<LaidOutBuilding> layout_buildings(const std::vector<MapPin>& pins,
                                              const MapView& view,
                                              double viewport_w, double viewport_h,
                                              int plate_w, int plate_h,
                                              const BuildingLayoutOptions& opts) {
  std::vector<LaidOutBuilding> out;
  if (!opts.enabled || plate_w <= 0 || plate_h <= 0 || !std::isfinite(view.zoom) ||
      view.zoom < kBuildingZoomFadeStart) {
    return out;
  }

  const std::string query_lower = to_lower_ascii(opts.search_query);
  const bool cull_viewport = (viewport_w > 0.0 && viewport_h > 0.0);
  const Rect2D vp_padded{-64.0, -64.0, viewport_w + 128.0, viewport_h + 128.0};

  for (const auto& pin : pins) {
    for (const auto& b : pin.buildings) {
      if (opts.undecided_only && !b.is_undecided()) continue;

      const BuildingLayerStyle st = compute_building_layer_style(
          b.placement_confidence, b.coord_confidence, view.zoom, opts.nudge_mode);
      if (!st.visible || st.effective_opacity <= 0.01) continue;

      double bu = b.u;
      double bv = b.v;
      if (!opts.uv_overrides.empty()) {
        auto it = opts.uv_overrides.find(building_override_key(pin.id, b.id));
        if (it == opts.uv_overrides.end() && !pin.region_id.empty() && pin.region_id != pin.id) {
          it = opts.uv_overrides.find(building_override_key(pin.region_id, b.id));
        }
        if (it != opts.uv_overrides.end()) {
          bu = it->second.x;
          bv = it->second.y;
        }
      }

      const Point2D sc = uv_to_screen(view, bu, bv, plate_w, plate_h);
      const double half = st.marker_size_px * 0.5;
      const Rect2D rect{sc.x - half, sc.y - half, st.marker_size_px, st.marker_size_px};
      if (cull_viewport && !rect.intersects(vp_padded)) continue;

      LaidOutBuilding item;
      item.region_id = pin.id;
      item.building_id = b.id;
      item.region_title = pin.title;
      item.title = b.title;
      item.source = b.source;
      item.kind = b.kind;
      item.u = bu;
      item.v = bv;
      item.sx = sc.x;
      item.sy = sc.y;
      item.rect = rect;
      item.opacity = st.effective_opacity;
      item.desaturation = st.desaturation;
      item.sprite_allowed = st.sprite_allowed;
      item.dimmed = !query_lower.empty() && !b.matches_query(query_lower) &&
                    !pin.matches_query(query_lower);
      item.selected = (!opts.selected_building_id.empty() &&
                       opts.selected_building_id == b.id &&
                       (opts.selected_region_id.empty() || opts.selected_region_id == pin.id));
      item.hovered = (!opts.hovered_building_id.empty() &&
                      opts.hovered_building_id == b.id &&
                      (opts.hovered_region_id.empty() || opts.hovered_region_id == pin.id));
      item.placement_confidence = b.placement_confidence;
      item.coord_confidence = b.coord_confidence;
      out.push_back(std::move(item));
    }
  }

  // Paint order: dimmed first, normal middle, selected/hovered last (topmost within L2.5).
  std::stable_sort(out.begin(), out.end(), [](const LaidOutBuilding& a, const LaidOutBuilding& b) {
    if (a.hovered != b.hovered) return a.hovered < b.hovered;
    if (a.selected != b.selected) return a.selected < b.selected;
    if (a.dimmed != b.dimmed) return a.dimmed > b.dimmed;
    if (a.region_id != b.region_id) return a.region_id < b.region_id;
    return a.building_id < b.building_id;
  });
  return out;
}

std::optional<std::size_t> hit_test_buildings(const std::vector<LaidOutBuilding>& buildings,
                                              double sx, double sy,
                                              double extra_hit_pad_px) {
  for (std::size_t k = buildings.size(); k > 0; --k) {
    const std::size_t idx = k - 1;
    if (buildings[idx].rect.expanded(extra_hit_pad_px).contains(sx, sy)) {
      return idx;
    }
  }
  return std::nullopt;
}

}  // namespace rp::dashboard::atlas
