// Street-corner surroundings, footprint clearance tests and the Walk start position.
#include "scene_placement.hpp"

#include <algorithm>
#include <cmath>

#include "scene_placement_detail.hpp"

namespace rp::dashboard::atlas_scene {

namespace {

using namespace detail_placement;

// How far the street corner may move to get off a building footprint.
constexpr double kCornerSearchM = 160.0;
constexpr double kCornerSearchStepM = 2.0;
// Paths shorter than this (the corner pad nearly touches the wall) are not drawn.
constexpr double kMinPathM = 3.0;
constexpr int kMaxPaths = 6;

Aabb2 grown(const Aabb2& b, double by) {
  return {b.min_x - by, b.min_z - by, b.max_x + by, b.max_z + by};
}

// Parameter interval [t0, t1] where the full line p + t*d (d unit) is inside `b`.
bool line_box_interval(double px, double pz, double dx, double dz, const Aabb2& b, double& t0,
                       double& t1) {
  t0 = -kInf;
  t1 = kInf;
  const double p[2] = {px, pz};
  const double d[2] = {dx, dz};
  const double lo[2] = {b.min_x, b.min_z};
  const double hi[2] = {b.max_x, b.max_z};
  for (int i = 0; i < 2; ++i) {
    if (std::fabs(d[i]) < 1e-12) {
      if (p[i] < lo[i] || p[i] > hi[i]) return false;
      continue;
    }
    double a = (lo[i] - p[i]) / d[i];
    double c = (hi[i] - p[i]) / d[i];
    if (a > c) std::swap(a, c);
    t0 = std::max(t0, a);
    t1 = std::min(t1, c);
  }
  return t0 <= t1;
}

// Interval of t where a band of half-width hw, centred on the line p + t*d and swept along
// it, touches box `b` (the band's cross-section is the segment p + t*d ± hw*n). Exact for a
// box: the extremes are a band edge entering/leaving a face or a box corner on the band.
bool band_box_interval(double px, double pz, double dx, double dz, double hw, const Aabb2& b,
                       double& t_in, double& t_out) {
  const double nx = -dz;
  const double nz = dx;
  t_in = kInf;
  t_out = -kInf;
  for (const double u : {-hw, hw}) {
    double a = 0.0;
    double c = 0.0;
    if (line_box_interval(px + u * nx, pz + u * nz, dx, dz, b, a, c)) {
      t_in = std::min(t_in, a);
      t_out = std::max(t_out, c);
    }
  }
  const double cx[4] = {b.min_x, b.max_x, b.max_x, b.min_x};
  const double cz[4] = {b.min_z, b.min_z, b.max_z, b.max_z};
  for (int k = 0; k < 4; ++k) {
    const double vx = cx[k] - px;
    const double vz = cz[k] - pz;
    if (std::fabs(vx * nx + vz * nz) <= hw) {
      const double t = vx * dx + vz * dz;
      t_in = std::min(t_in, t);
      t_out = std::max(t_out, t);
    }
  }
  return t_in <= t_out;
}

}  // namespace

std::vector<SurroundingPiece> build_surroundings(const std::vector<BuildingSite>& sites,
                                                 unsigned seed) {
  (void)seed;
  std::vector<SurroundingPiece> out;

  std::vector<std::size_t> placed;
  std::vector<Aabb2> boxes;
  for (std::size_t i = 0; i < sites.size(); ++i) {
    if (!sites[i].placed) continue;
    placed.push_back(i);
    boxes.push_back(site_aabb(sites[i]));
  }

  // 1. Street corner: the origin, or the nearest spot whose pad keeps clear of every footprint.
  const double half_pad = kStreetCornerPadM * 0.5;
  auto pad_free = [&](double cx, double cz) {
    const Aabb2 pad{cx - half_pad, cz - half_pad, cx + half_pad, cz + half_pad};
    for (const Aabb2& b : boxes) {
      if (aabb_separation(pad, b) < kOverlapPaddingM) return false;
    }
    return true;
  };
  bool corner = pad_free(0.0, 0.0);
  double cx = 0.0;
  double cz = 0.0;
  for (double r = kCornerSearchStepM; !corner && r <= kCornerSearchM; r += kCornerSearchStepM) {
    // South (+Z, toward the default camera) first, then alternating east/west of it.
    for (int k = 0; k < 16 && !corner; ++k) {
      const int step = (k + 1) / 2;
      const double ang = (k % 2 == 1 ? 1.0 : -1.0) * step * 22.5 * kPi / 180.0;
      const double x = r * std::sin(ang);
      const double z = r * std::cos(ang);
      if (pad_free(x, z)) {
        corner = true;
        cx = x;
        cz = z;
      }
    }
  }
  if (!corner) return out;  // no free ground near the origin: draw the buildings only

  out.push_back({SurroundingKind::Ground, cx, -0.08, cz, kStreetCornerPadM, 0.16,
                 kStreetCornerPadM, 0.0});

  // 2. Paths from the pad edge toward nearby buildings, stopping kOverlapPaddingM short of
  // the wall; dropped when another building is in the way. Before the props so the props
  // paint over them.
  std::vector<std::size_t> order(placed.size());
  for (std::size_t k = 0; k < order.size(); ++k) order[k] = k;
  auto dist_of = [&](std::size_t k) {
    const BuildingSite& s = sites[placed[k]];
    return std::hypot(s.east_m - cx, s.south_m - cz);
  };
  std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
    const double da = dist_of(a);
    const double db = dist_of(b);
    if (da != db) return da < db;
    return sites[placed[a]].id < sites[placed[b]].id;
  });
  const double hw = kPathWidthM * 0.5;
  int paths = 0;
  for (const std::size_t k : order) {
    if (paths >= kMaxPaths) break;
    const BuildingSite& site = sites[placed[k]];
    const double dist = dist_of(k);
    if (dist < 1e-6) continue;
    const double dx = (site.east_m - cx) / dist;
    const double dz = (site.south_m - cz) / dist;
    const double tx = std::fabs(dx) > 1e-12 ? half_pad / std::fabs(dx) : kInf;
    const double tz = std::fabs(dz) > 1e-12 ? half_pad / std::fabs(dz) : kInf;
    const double t_start = std::min(tx, tz);
    double t_in = 0.0;
    double t_out = 0.0;
    if (!band_box_interval(cx, cz, dx, dz, hw, grown(boxes[k], kOverlapPaddingM), t_in, t_out)) {
      continue;
    }
    const double t_end = t_in;
    if (t_end - t_start < kMinPathM || t_end - t_start > kPathReachM) continue;
    bool blocked = false;
    for (std::size_t j = 0; j < boxes.size() && !blocked; ++j) {
      if (j == k) continue;
      double a = 0.0;
      double b = 0.0;
      if (band_box_interval(cx, cz, dx, dz, hw, grown(boxes[j], kOverlapPaddingM), a, b) &&
          a < t_end && b > t_start) {
        blocked = true;
      }
    }
    if (blocked) continue;
    const double mid = 0.5 * (t_start + t_end);
    const double yaw = std::atan2(dx, dz) * 180.0 / kPi;
    out.push_back({SurroundingKind::Path, cx + dx * mid, 0.04, cz + dz * mid, kPathWidthM, 0.08,
                   t_end - t_start, yaw});
    ++paths;
  }

  // 3. Street-corner props, laid out relative to the pad centre.
  for (int i = 0; i < 10; ++i) {
    const double x = -6.1 + static_cast<double>(i) * 0.8;
    out.push_back({SurroundingKind::Pavement, cx + x, 0.11, cz + 1.22, 0.775, 0.17, 1.48, 0.0});
  }
  out.push_back({SurroundingKind::Curb, cx - 2.5, 0.13, cz + 0.46, 8.4, 0.26, 0.18, 0.0});
  out.push_back({SurroundingKind::Lamp, cx + 4.1, 0.0, cz - 0.05, 0.18, 4.02, 0.18, 0.0});
  out.push_back({SurroundingKind::Crate, cx + 3.4, 0.0, cz + 2.1, 0.55, 0.48, 0.50, 8.0});
  out.push_back({SurroundingKind::Crate, cx + 4.05, 0.0, cz + 2.35, 0.42, 0.36, 0.40, -12.0});
  out.push_back({SurroundingKind::Crate, cx + 3.7, 0.48, cz + 2.2, 0.38, 0.32, 0.36, 4.0});
  out.push_back({SurroundingKind::Drain, cx + 3.65, 0.055, cz - 2.25, 1.0, 0.05, 0.52, 0.0});
  return out;
}

bool point_clear_of_sites(double x, double z, const std::vector<BuildingSite>& sites,
                          double padding_m) {
  for (const auto& s : sites) {
    if (!s.placed) continue;
    const Aabb2 b = grown(site_aabb(s), padding_m);
    if (x > b.min_x && x < b.max_x && z > b.min_z && z < b.max_z) return false;
  }
  return true;
}

bool point_hidden_by_sites(const Vec3& eye, const Vec3& point, const std::vector<BuildingSite>& sites,
                           std::size_t self_index) {
  const double d[3] = {point.x - eye.x, point.y - eye.y, point.z - eye.z};
  const double o[3] = {eye.x, eye.y, eye.z};
  for (std::size_t i = 0; i < sites.size(); ++i) {
    if (i == self_index || !sites[i].placed) continue;
    const Aabb2 b = site_aabb(sites[i]);
    const double lo[3] = {b.min_x, 0.0, b.min_z};
    const double hi[3] = {b.max_x, sites[i].footprint.height_m, b.max_z};
    double t0 = 0.0;
    double t1 = 1.0 - 1e-6;  // the label point itself does not count
    bool miss = false;
    for (int a = 0; a < 3 && !miss; ++a) {
      if (std::fabs(d[a]) < 1e-12) {
        if (o[a] < lo[a] || o[a] > hi[a]) miss = true;
        continue;
      }
      double ta = (lo[a] - o[a]) / d[a];
      double tb = (hi[a] - o[a]) / d[a];
      if (ta > tb) std::swap(ta, tb);
      t0 = std::max(t0, ta);
      t1 = std::min(t1, tb);
      if (t0 > t1) miss = true;
    }
    if (!miss) return true;
  }
  return false;
}

Vec3 walk_start_position(const std::vector<BuildingSite>& sites,
                         const std::vector<SurroundingPiece>& surroundings) {
  for (const auto& p : surroundings) {
    if (p.kind != SurroundingKind::Ground) continue;
    // The pad's four quarter points are off the curb, pavement, lamp, crates and drain
    // (they sit within 7 m of the centre line z = 0 .. 2.6). Take the one farthest from
    // every footprint, so the walker sees the buildings instead of standing at a wall.
    Vec3 best{p.x, 0.0, p.z};
    double best_d = -1.0;
    for (const double sx : {-0.25, 0.25}) {
      for (const double sz : {0.3, -0.3}) {
        const double x = p.x + sx * p.w;
        const double z = p.z + sz * p.d;
        if (!point_clear_of_sites(x, z, sites)) continue;
        double d = kInf;
        for (const auto& s : sites) {
          if (s.placed) d = std::min(d, point_box_distance(x, z, site_aabb(s)));
        }
        if (d > best_d + 1e-9) {
          best_d = d;
          best = {x, 0.0, z};
        }
      }
    }
    if (best_d >= 0.0) return best;
    if (point_clear_of_sites(p.x, p.z, sites)) return {p.x, 0.0, p.z};
  }
  // No pad: nearest clear point to the origin, searched outward (south first).
  if (point_clear_of_sites(0.0, 0.0, sites)) return {0.0, 0.0, 0.0};
  for (double r = kCornerSearchStepM; r <= 4.0 * kCornerSearchM; r += kCornerSearchStepM) {
    for (int k = 0; k < 16; ++k) {
      const int step = (k + 1) / 2;
      const double ang = (k % 2 == 1 ? 1.0 : -1.0) * step * 22.5 * kPi / 180.0;
      const double x = r * std::sin(ang);
      const double z = r * std::cos(ang);
      if (point_clear_of_sites(x, z, sites)) return {x, 0.0, z};
    }
  }
  return {0.0, 0.0, 0.0};
}

}  // namespace rp::dashboard::atlas_scene
