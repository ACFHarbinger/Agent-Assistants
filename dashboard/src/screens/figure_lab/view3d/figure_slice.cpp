#include "screens/figure_lab/view3d/figure_slice.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <utility>

namespace rp::dashboard::figure_lab {

namespace {

constexpr double kCellsPerHeight = 500.0;  // grid cell = height / 500
constexpr int kMaxCells = 2048;            // per side
constexpr double kPartFloor = 0.012;       // parts thinner than this share of height are ignored
constexpr double kPi = 3.14159265358979323846;
// Facing is only read from a cut clearly longer one way: variance ratio 1.8 (about 1.34 : 1
// in spread). Rounder cuts (hips in a skirt) give a noisy axis.
constexpr double kFacingAnisotropy = 1.8;

// The segment where the plane y = y0 meets triangle (a, b, c); false when it misses.
bool cut_triangle(const float* v, double y0, SliceSegment& out) {
  double d[3];
  for (int k = 0; k < 3; ++k) {
    d[k] = static_cast<double>(v[k * 3 + 1]) - y0;
    if (d[k] == 0.0) d[k] = 1e-12;  // a vertex on the plane counts as above it
  }
  const bool s0 = d[0] > 0, s1 = d[1] > 0, s2 = d[2] > 0;
  if (s0 == s1 && s1 == s2) return false;
  double pts[2][2];
  int n = 0;
  const int edges[3][2] = {{0, 1}, {1, 2}, {2, 0}};
  for (const auto& e : edges) {
    const double da = d[e[0]], db = d[e[1]];
    if ((da > 0) == (db > 0)) continue;
    const double t = da / (da - db);
    const float* a = v + e[0] * 3;
    const float* b = v + e[1] * 3;
    pts[n][0] = a[0] + t * (static_cast<double>(b[0]) - a[0]);
    pts[n][1] = a[2] + t * (static_cast<double>(b[2]) - a[2]);
    if (++n == 2) break;
  }
  if (n != 2) return false;
  out = SliceSegment{pts[0][0], pts[0][1], pts[1][0], pts[1][1]};
  return true;
}

}  // namespace

FigureSlice intersect_plane(const FigureMesh& figure, double y) {
  FigureSlice s;
  s.y = y;

  const std::size_t tris = figure.positions.size() / 9;
  double min_x = std::numeric_limits<double>::infinity(), max_x = -min_x;
  double min_z = min_x, max_z = -min_x;
  for (std::size_t t = 0; t < tris; ++t) {
    const float* v = figure.positions.data() + t * 9;
    const float lo = std::min({v[1], v[4], v[7]});
    const float hi = std::max({v[1], v[4], v[7]});
    if (static_cast<double>(hi) < y || static_cast<double>(lo) > y) continue;
    SliceSegment seg;
    if (!cut_triangle(v, y, seg)) continue;
    s.segments.push_back(seg);
    min_x = std::min({min_x, seg.x0, seg.x1});
    max_x = std::max({max_x, seg.x0, seg.x1});
    min_z = std::min({min_z, seg.z0, seg.z1});
    max_z = std::max({max_z, seg.z0, seg.z1});
  }
  if (s.segments.empty()) return s;
  s.min_x = min_x;
  s.max_x = max_x;
  s.min_z = min_z;
  s.max_z = max_z;
  return s;
}

FigureSlice slice_figure(const FigureMesh& figure, double y, double reference_height) {
  FigureSlice s = intersect_plane(figure, y);
  const double ref = reference_height > 0 ? reference_height : figure.height;
  if (ref <= 0 || s.empty()) return s;
  const double min_x = s.min_x, max_x = s.max_x, min_z = s.min_z, max_z = s.max_z;

  // Grid over the cut, two empty cells of margin so the fill can go round everything.
  double cell = ref / kCellsPerHeight;
  const double span = std::max(max_x - min_x, max_z - min_z);
  if (span / cell > kMaxCells - 8) cell = span / (kMaxCells - 8);
  const double gx0 = min_x - 2 * cell, gz0 = min_z - 2 * cell;
  const int nx = static_cast<int>(std::ceil((max_x - min_x) / cell)) + 5;
  const int nz = static_cast<int>(std::ceil((max_z - min_z) / cell)) + 5;
  const auto idx = [nx](int ix, int iz) { return static_cast<std::size_t>(iz) * static_cast<std::size_t>(nx) + static_cast<std::size_t>(ix); };
  // 0 = unknown, 1 = wall, 2 = outside, 3+ = part label
  std::vector<std::int32_t> grid(static_cast<std::size_t>(nx) * static_cast<std::size_t>(nz), 0);
  const auto cell_x = [&](double x) { return std::clamp(static_cast<int>((x - gx0) / cell), 0, nx - 1); };
  const auto cell_z = [&](double z) { return std::clamp(static_cast<int>((z - gz0) / cell), 0, nz - 1); };
  for (const auto& seg : s.segments) {
    const double len = std::hypot(seg.x1 - seg.x0, seg.z1 - seg.z0);
    const int steps = std::max(1, static_cast<int>(std::ceil(len / (cell * 0.5))));
    for (int i = 0; i <= steps; ++i) {
      const double t = static_cast<double>(i) / steps;
      grid[idx(cell_x(seg.x0 + t * (seg.x1 - seg.x0)), cell_z(seg.z0 + t * (seg.z1 - seg.z0)))] = 1;
    }
  }

  // Flood the outside from the border (4-connected, so a diagonal wall still holds).
  std::vector<std::pair<int, int>> stack;
  const auto seed_outside = [&](int ix, int iz) {
    std::int32_t& g = grid[idx(ix, iz)];
    if (g == 0) {
      g = 2;
      stack.emplace_back(ix, iz);
    }
  };
  for (int ix = 0; ix < nx; ++ix) {
    seed_outside(ix, 0);
    seed_outside(ix, nz - 1);
  }
  for (int iz = 0; iz < nz; ++iz) {
    seed_outside(0, iz);
    seed_outside(nx - 1, iz);
  }
  while (!stack.empty()) {
    const auto [ix, iz] = stack.back();
    stack.pop_back();
    if (ix > 0) seed_outside(ix - 1, iz);
    if (ix + 1 < nx) seed_outside(ix + 1, iz);
    if (iz > 0) seed_outside(ix, iz - 1);
    if (iz + 1 < nz) seed_outside(ix, iz + 1);
  }

  // Label solid parts (walls and enclosed cells), 8-connected.
  struct Moments {
    double n = 0, sx = 0, sz = 0, sxx = 0, szz = 0, sxz = 0;
  };
  std::vector<SlicePart> parts;
  std::vector<Moments> moments;
  std::vector<std::int32_t> labels;
  const double cell_area = cell * cell;
  std::int32_t label = 3;
  for (int iz = 0; iz < nz; ++iz) {
    for (int ix = 0; ix < nx; ++ix) {
      const std::int32_t g = grid[idx(ix, iz)];
      if (g != 0 && g != 1) continue;
      SlicePart part;
      part.min_x = part.min_z = std::numeric_limits<double>::infinity();
      part.max_x = part.max_z = -part.min_x;
      Moments m;
      grid[idx(ix, iz)] = label;
      stack.emplace_back(ix, iz);
      while (!stack.empty()) {
        const auto [cx, cz] = stack.back();
        stack.pop_back();
        const double x = gx0 + (cx + 0.5) * cell, z = gz0 + (cz + 0.5) * cell;
        part.min_x = std::min(part.min_x, x - 0.5 * cell);
        part.max_x = std::max(part.max_x, x + 0.5 * cell);
        part.min_z = std::min(part.min_z, z - 0.5 * cell);
        part.max_z = std::max(part.max_z, z + 0.5 * cell);
        m.n += 1;
        m.sx += x;
        m.sz += z;
        m.sxx += x * x;
        m.szz += z * z;
        m.sxz += x * z;
        for (int dz = -1; dz <= 1; ++dz) {
          for (int dx = -1; dx <= 1; ++dx) {
            const int qx = cx + dx, qz = cz + dz;
            if (qx < 0 || qz < 0 || qx >= nx || qz >= nz) continue;
            std::int32_t& q = grid[idx(qx, qz)];
            if (q == 0 || q == 1) {
              q = label;
              stack.emplace_back(qx, qz);
            }
          }
        }
      }
      part.area = m.n * cell_area;
      parts.push_back(part);
      moments.push_back(m);
      labels.push_back(label);
      ++label;
    }
  }

  // Exact extents from the segments themselves: every segment lies on wall cells of one part.
  {
    std::vector<bool> seen(parts.size(), false);
    for (const auto& seg : s.segments) {
      const std::int32_t l = grid[idx(cell_x(0.5 * (seg.x0 + seg.x1)), cell_z(0.5 * (seg.z0 + seg.z1)))];
      if (l < 3) continue;
      const std::size_t i = static_cast<std::size_t>(l - 3);
      if (i >= parts.size()) continue;
      SlicePart& p = parts[i];
      if (!seen[i]) {
        seen[i] = true;
        p.min_x = std::min(seg.x0, seg.x1);
        p.max_x = std::max(seg.x0, seg.x1);
        p.min_z = std::min(seg.z0, seg.z1);
        p.max_z = std::max(seg.z0, seg.z1);
      }
      p.min_x = std::min({p.min_x, seg.x0, seg.x1});
      p.max_x = std::max({p.max_x, seg.x0, seg.x1});
      p.min_z = std::min({p.min_z, seg.z0, seg.z1});
      p.max_z = std::max({p.max_z, seg.z0, seg.z1});
    }
  }
  // Drop slivers (loose strands, single stray triangles).
  {
    const double floor = kPartFloor * ref;
    std::size_t w = 0;
    for (std::size_t i = 0; i < parts.size(); ++i) {
      if (parts[i].width() < floor && parts[i].depth() < floor) continue;
      parts[w] = parts[i];
      moments[w] = moments[i];
      labels[w] = labels[i];
      ++w;
    }
    parts.resize(w);
    moments.resize(w);
    labels.resize(w);
  }
  if (parts.empty()) return s;

  // Largest first.
  std::vector<std::size_t> order(parts.size());
  for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
  std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return parts[a].area > parts[b].area; });
  std::vector<Moments> sorted_m;
  std::vector<std::int32_t> sorted_labels;
  for (std::size_t i : order) {
    s.parts.push_back(parts[i]);
    sorted_m.push_back(moments[i]);
    sorted_labels.push_back(labels[i]);
  }

  // The body: the part whose cells hold the centre line, else the largest whose x range does.
  const bool centre_in_grid = 0.0 >= gx0 && 0.0 < gx0 + nx * cell && 0.0 >= gz0 && 0.0 < gz0 + nz * cell;
  const std::int32_t at_centre = centre_in_grid ? grid[idx(cell_x(0.0), cell_z(0.0))] : 0;
  for (std::size_t i = 0; i < sorted_labels.size() && at_centre >= 3; ++i) {
    if (sorted_labels[i] == at_centre) {
      s.body = static_cast<int>(i);
      break;
    }
  }
  if (!s.has_body()) {
    for (std::size_t i = 0; i < s.parts.size(); ++i) {
      if (s.parts[i].min_x <= 0.0 && s.parts[i].max_x >= 0.0) {
        s.body = static_cast<int>(i);
        break;
      }
    }
  }

  // Spans along x: the parts' x ranges merged where they overlap.
  std::vector<std::pair<double, double>> ranges;
  for (const auto& p : s.parts) ranges.emplace_back(p.min_x, p.max_x);
  std::sort(ranges.begin(), ranges.end());
  double end = -std::numeric_limits<double>::infinity();
  for (const auto& r : ranges) {
    if (r.first > end + cell) ++s.spans;
    end = std::max(end, r.second);
  }

  if (s.has_body()) {
    const SlicePart& b = s.parts[static_cast<std::size_t>(s.body)];
    for (std::size_t i = 0; i < s.parts.size(); ++i) {
      if (static_cast<int>(i) == s.body) continue;
      const SlicePart& p = s.parts[i];
      const bool x_overlap = p.max_x > b.min_x && p.min_x < b.max_x;
      if (x_overlap) {
        ++s.behind;
      } else {
        ++s.beside;
      }
    }
    // Facing: the long axis of the body's cells.
    const Moments& m = sorted_m[static_cast<std::size_t>(s.body)];
    if (m.n > 8) {
      const double mx = m.sx / m.n, mz = m.sz / m.n;
      const double cxx = m.sxx / m.n - mx * mx;
      const double czz = m.szz / m.n - mz * mz;
      const double cxz = m.sxz / m.n - mx * mz;
      const double tr = cxx + czz;
      const double disc = std::sqrt(std::max(0.0, (cxx - czz) * (cxx - czz) / 4 + cxz * cxz));
      const double l1 = tr / 2 + disc, l2 = tr / 2 - disc;
      if (l2 > 0) s.elongation = l1 / l2;
      if (l2 > 0 && l1 / l2 > kFacingAnisotropy) {
        double deg = 0.5 * std::atan2(2 * cxz, cxx - czz) * 180.0 / kPi;
        if (deg > 90) deg -= 180;
        if (deg < -90) deg += 180;
        s.facing_deg = deg;
      }
    }
  }
  return s;
}

std::optional<double> figure_facing(const FigureMesh& figure, double reference_height) {
  std::optional<double> best;
  double best_elongation = 0;
  // A04: facing from the shoulder and hip slice axes, not from the camera.
  for (double at : {0.50, 0.52, 0.54, 0.70, 0.74, 0.78}) {
    const FigureSlice s = slice_figure(figure, at * figure.height, reference_height);
    if (s.facing_deg && s.elongation > best_elongation) {
      best = s.facing_deg;
      best_elongation = s.elongation;
    }
  }
  return best;
}

}  // namespace rp::dashboard::figure_lab
