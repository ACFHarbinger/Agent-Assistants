// Orbit framing of the scene or one site, site cycling and the painter's order.
#include "scene_placement.hpp"

#include <algorithm>
#include <cmath>

#include "scene_placement_detail.hpp"

namespace rp::dashboard::atlas_scene {

namespace {

using namespace detail_placement;

// Use one projection test for both entering the street and cycling landmarks.
bool fit_corners(SceneCamera cam, const std::vector<Vec3>& pts, double vw, double vh,
                 SceneFraming& out, double near_d, double far_d, double margin) {
  cam.yaw_deg = out.yaw_deg;
  cam.pitch_deg = out.pitch_deg;
  auto fits = [&](double distance) {
    cam.distance = distance;
    for (const Vec3& q : pts) {
      const auto p = cam.project(q, vw, vh);
      if (!p.visible || p.x < margin * vw || p.x > (1.0 - margin) * vw ||
          p.y < margin * vh || p.y > (1.0 - margin) * vh) {
        return false;
      }
    }
    return true;
  };
  out.distance = far_d;
  if (!fits(far_d)) return false;
  if (fits(near_d)) {
    out.distance = near_d;
    return true;
  }
  for (int i = 0; i < 40; ++i) {
    const double mid = 0.5 * (near_d + far_d);
    (fits(mid) ? far_d : near_d) = mid;
  }
  out.distance = far_d;
  return true;
}

// The diagonal view of a long wall magnifies its nearer end. Face its long
// side squarely before giving up on the building. Keep the extra clearance
// below the 110 m wheel-out transition, even for the widest landmarks.
bool fit_facade(const SceneCamera& cam, const std::vector<Vec3>& pts, double vw, double vh,
                SceneFraming& out) {
  if (pts.empty()) return false;
  const double width = pts.back().x - pts.front().x;
  const double depth = pts.back().z - pts.front().z;
  SceneFraming face = out;
  face.pitch_deg = 12.0;
  face.yaw_deg = width >= depth ? 0.0 : 90.0;
  constexpr double kLastStreetDistanceM = 109.0;
  if (fit_corners(cam, pts, vw, vh, face, kFrameMinDistanceM, kFrameMaxDistanceM, kFrameMarginFrac) ||
      fit_corners(cam, pts, vw, vh, face, kFrameMinDistanceM, kLastStreetDistanceM, kFrameMarginFrac * 0.5)) {
    out = face;
    return true;
  }
  // Gardens and quays extend the box on all four sides. Use the same
  // minimum pitch as the orbit control to fit a wide plot with its margin.
  face.pitch_deg = 5.0;
  if (!fit_corners(cam, pts, vw, vh, face, kFrameMinDistanceM, kLastStreetDistanceM,
                   kFrameMarginFrac * 0.5)) {
    return false;
  }
  out = face;
  return true;
}

}  // namespace

SceneFraming frame_scene(const std::vector<BuildingSite>& sites,
                         const std::vector<SurroundingPiece>& surroundings, double fov_y_deg,
                         double aspect) {
  SceneFraming f;
  // Buildings near the origin, else the nearest one within reach.
  std::vector<const BuildingSite*> focus;
  const BuildingSite* nearest = nullptr;
  double nearest_d = kInf;
  for (const auto& s : sites) {
    if (!s.placed) continue;
    const double d = point_box_distance(0.0, 0.0, site_aabb(s));
    if (d <= kFrameNearM) focus.push_back(&s);
    if (d < nearest_d) {
      nearest_d = d;
      nearest = &s;
    }
  }
  if (focus.empty() && nearest && nearest_d <= kFrameReachM) focus.push_back(nearest);
  // Nearest the origin first, so the fallback below drops the farthest building first.
  std::stable_sort(focus.begin(), focus.end(), [](const BuildingSite* a, const BuildingSite* b) {
    return point_box_distance(0.0, 0.0, site_aabb(*a)) < point_box_distance(0.0, 0.0, site_aabb(*b));
  });

  SceneCamera cam;
  cam.reset();
  cam.yaw_deg = f.yaw_deg;
  cam.pitch_deg = f.pitch_deg;
  cam.fov_y_deg = std::clamp(fov_y_deg, 10.0, 120.0);
  const double vh = 1000.0;
  const double vw = vh * std::clamp(aspect, 0.2, 5.0);

  // Frames the pad (when with_pad) plus focus[first, first + n): target and the closest
  // distance that fits. False when the group does not fit even at kFrameMaxDistanceM
  // (`out` then holds that widest view).
  auto frame_group = [&](bool with_pad, std::size_t first, std::size_t n, SceneFraming& out) {
    // What must be on screen: the corners of the pad (up to the lamp top) and of every
    // framed building's footprint box at its height. The union box's empty corners do not count.
    std::vector<Vec3> pts;
    double lo[3] = {kInf, kInf, kInf};
    double hi[3] = {-kInf, -kInf, -kInf};
    auto add_box = [&](const Aabb2& b, double y0, double y1) {
      for (const double x : {b.min_x, b.max_x}) {
        for (const double y : {y0, y1}) {
          for (const double z : {b.min_z, b.max_z}) pts.push_back({x, y, z});
        }
      }
      lo[0] = std::min(lo[0], b.min_x);
      hi[0] = std::max(hi[0], b.max_x);
      lo[1] = std::min(lo[1], y0);
      hi[1] = std::max(hi[1], y1);
      lo[2] = std::min(lo[2], b.min_z);
      hi[2] = std::max(hi[2], b.max_z);
    };
    out.framed_pad = false;
    for (const auto& p : surroundings) {
      if (with_pad && p.kind == SurroundingKind::Ground) {
        add_box(piece_aabb(p), 0.0, 4.5);  // pad up to the lamp top
        out.framed_pad = true;
      }
    }
    out.framed_ids.clear();
    for (std::size_t k = first; k < first + n && k < focus.size(); ++k) {
      add_box(site_aabb(*focus[k]), 0.0, std::max(1.0, focus[k]->footprint.height_m));
      out.framed_ids.push_back(focus[k]->id);
    }
    if (pts.empty()) return true;  // nothing to frame: default street view at the origin

    out.target_x = 0.5 * (lo[0] + hi[0]);
    out.target_y = 0.5 * (lo[1] + hi[1]);
    out.target_z = 0.5 * (lo[2] + hi[2]);
    cam.target = {out.target_x, out.target_y, out.target_z};

    if (fit_corners(cam, pts, vw, vh, out, kFrameMinDistanceM, kFrameMaxDistanceM, kFrameMarginFrac)) {
      return true;
    }
    return !with_pad && n == 1 && fit_facade(cam, pts, vw, vh, out);
  };

  // 1. The pad with every focus building, dropping the farthest until the group fits.
  SceneFraming widest = f;
  for (std::size_t n = focus.size(); n >= 1; --n) {
    SceneFraming attempt = f;
    if (frame_group(true, 0, n, attempt)) return attempt;
    if (n == focus.size()) widest = attempt;
  }
  if (focus.empty()) {
    frame_group(true, 0, 0, widest);
    return widest;  // the pad alone (or the default view when there is nothing at all)
  }
  // 2. The pad and the nearest building are too far apart for one view (an entry 50-110 m
  // from it): frame that building alone, whole, since it is what the entry was aimed at.
  {
    SceneFraming attempt = f;
    if (frame_group(false, 0, 1, attempt)) return attempt;
  }
  // 3. A building too big for any view: the pad alone, else the widest view of the group.
  const bool has_pad = std::any_of(surroundings.begin(), surroundings.end(), [](const auto& p) {
    return p.kind == SurroundingKind::Ground;
  });
  if (has_pad) {
    SceneFraming attempt = f;
    if (frame_group(true, 0, 0, attempt)) return attempt;
  }
  return widest;
}

SceneFraming frame_site(const BuildingSite& site, double fov_y_deg, double aspect, double yaw_deg,
                        double pitch_deg) {
  SceneFraming out;
  const double height = std::max(1.0, site.footprint.height_m);
  out.target_x = site.east_m;
  out.target_y = 0.5 * height;
  out.target_z = site.south_m;
  out.yaw_deg = std::isfinite(yaw_deg) ? yaw_deg : 32.0;
  out.pitch_deg = std::isfinite(pitch_deg) ? std::clamp(pitch_deg, 10.0, 60.0) : 22.0;
  out.framed_pad = false;
  if (!site.id.empty()) out.framed_ids.push_back(site.id);

  SceneCamera cam;
  cam.reset();
  cam.target = {out.target_x, out.target_y, out.target_z};
  cam.yaw_deg = out.yaw_deg;
  cam.pitch_deg = out.pitch_deg;
  cam.fov_y_deg = std::clamp(fov_y_deg, 10.0, 120.0);
  const double vh = 1000.0;
  const double vw = vh * std::clamp(aspect, 0.2, 5.0);

  const Aabb2 b = site_aabb(site);
  std::vector<Vec3> pts;
  pts.reserve(8);
  for (const double x : {b.min_x, b.max_x}) {
    for (const double y : {0.0, height}) {
      for (const double z : {b.min_z, b.max_z}) pts.push_back({x, y, z});
    }
  }
  if (!fit_corners(cam, pts, vw, vh, out, 10.0, kFrameMaxDistanceM, kFrameMarginFrac)) {
    fit_facade(cam, pts, vw, vh, out);
  }
  return out;
}

int next_placed_site_index(const std::vector<BuildingSite>& sites, std::string_view current_id,
                           int delta) {
  std::vector<int> placed_indices;
  placed_indices.reserve(sites.size());
  int current_pos = -1;
  for (std::size_t i = 0; i < sites.size(); ++i) {
    if (!sites[i].placed) continue;
    if (!current_id.empty() && sites[i].id == current_id) {
      current_pos = static_cast<int>(placed_indices.size());
    }
    placed_indices.push_back(static_cast<int>(i));
  }
  if (placed_indices.empty()) return -1;
  const int n = static_cast<int>(placed_indices.size());
  if (current_pos < 0) {
    return delta < 0 ? placed_indices.back() : placed_indices.front();
  }
  const int step = (delta == 0) ? 0 : delta;
  const int next_pos = ((current_pos + step) % n + n) % n;
  return placed_indices[static_cast<std::size_t>(next_pos)];
}

std::vector<std::size_t> painter_order(const std::vector<Aabb2>& boxes, double eye_x, double eye_z) {
  const std::size_t n = boxes.size();
  auto centre_dist = [&](std::size_t i) {
    const Aabb2& b = boxes[i];
    return std::hypot(0.5 * (b.min_x + b.max_x) - eye_x, 0.5 * (b.min_z + b.max_z) - eye_z);
  };
  // behind[i][j]: i must be drawn before j (j may cover i, i can never cover j).
  std::vector<std::vector<char>> behind(n, std::vector<char>(n, 0));
  // +1: a in front of b along this axis' separating plane, -1: b in front, 0: no verdict.
  auto axis_verdict = [](double a_min, double a_max, double b_min, double b_max, double eye) {
    if (a_max < b_min) {  // a on the low side, the gap is (a_max, b_min)
      if (eye <= a_max) return 1;
      if (eye >= b_min) return -1;
      return 0;  // eye in the gap: a plane through the eye splits them on screen
    }
    if (b_max < a_min) {
      if (eye <= b_max) return -1;
      if (eye >= a_min) return 1;
      return 0;
    }
    return 2;  // no gap on this axis
  };
  for (std::size_t i = 0; i < n; ++i) {
    for (std::size_t j = i + 1; j < n; ++j) {
      const Aabb2& a = boxes[i];
      const Aabb2& b = boxes[j];
      const int vx = axis_verdict(a.min_x, a.max_x, b.min_x, b.max_x, eye_x);
      const int vz = axis_verdict(a.min_z, a.max_z, b.min_z, b.max_z, eye_z);
      int front = 0;  // +1: i in front, -1: j in front
      if (vx == 2 && vz == 2) {
        // Touching or overlapping footprints: nearer centre in front.
        front = centre_dist(i) <= centre_dist(j) ? 1 : -1;
      } else if (vx == 2 || vz == 2) {
        front = vx == 2 ? vz : vx;
      } else if (vx == vz || vz == 0) {
        front = vx;
      } else if (vx == 0) {
        front = vz;
      }
      // Separated on both axes with opposite verdicts: each plane rules out one way of
      // covering, so they cannot overlap on screen and need no order.
      if (front == 1) behind[j][i] = 1;
      if (front == -1) behind[i][j] = 1;
    }
  }
  // Kahn's algorithm, farthest ready object first; a cycle (rare: three objects covering
  // each other in turn) is broken by taking the farthest remaining object.
  std::vector<int> indeg(n, 0);
  for (std::size_t i = 0; i < n; ++i) {
    for (std::size_t j = 0; j < n; ++j) indeg[j] += behind[i][j];
  }
  std::vector<char> done(n, 0);
  std::vector<std::size_t> order;
  order.reserve(n);
  while (order.size() < n) {
    std::size_t pick = n;
    std::size_t far_any = n;
    for (std::size_t k = 0; k < n; ++k) {
      if (done[k]) continue;
      if (far_any == n || centre_dist(k) > centre_dist(far_any)) far_any = k;
      if (indeg[k] == 0 && (pick == n || centre_dist(k) > centre_dist(pick))) pick = k;
    }
    if (pick == n) pick = far_any;
    done[pick] = 1;
    order.push_back(pick);
    for (std::size_t j = 0; j < n; ++j) {
      if (behind[pick][j]) --indeg[j];
    }
  }
  return order;
}

}  // namespace rp::dashboard::atlas_scene
