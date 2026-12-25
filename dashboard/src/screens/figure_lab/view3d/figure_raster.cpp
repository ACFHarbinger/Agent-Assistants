#include "screens/figure_lab/view3d/figure_raster.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace rp::dashboard::figure_lab {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kSub = 16;  // sub-pixel steps

struct ScreenVertex {
  std::int64_t x = 0, y = 0;  // 1/16 px
  float depth = 0;
};

// Rasterises one triangle with the top-left rule and calls plot(px, py, w0, w1, w2) with the
// barycentric weights (summing to 1) for every pixel centre it covers.
template <typename Plot>
void raster_triangle(ScreenVertex a, ScreenVertex b, ScreenVertex c, int width, int height, Plot&& plot) {
  auto edge = [](const ScreenVertex& p, const ScreenVertex& q, std::int64_t x, std::int64_t y) {
    return (q.x - p.x) * (y - p.y) - (q.y - p.y) * (x - p.x);
  };
  std::int64_t area = edge(a, b, c.x, c.y);
  if (area == 0) return;
  if (area < 0) {
    std::swap(b, c);
    area = -area;
  }
  // Edge (p -> q) owns samples exactly on it when it is a "top" or "left" edge for this
  // winding; each shared edge is then drawn by exactly one of its two triangles.
  auto bias = [](const ScreenVertex& p, const ScreenVertex& q) -> std::int64_t {
    const std::int64_t dy = q.y - p.y, dx = q.x - p.x;
    const bool top_left = dy > 0 || (dy == 0 && dx < 0);
    return top_left ? 0 : -1;
  };
  const std::int64_t b0 = bias(b, c), b1 = bias(c, a), b2 = bias(a, b);

  const std::int64_t min_x = std::min({a.x, b.x, c.x}), max_x = std::max({a.x, b.x, c.x});
  const std::int64_t min_y = std::min({a.y, b.y, c.y}), max_y = std::max({a.y, b.y, c.y});
  // Pixel px's centre is at px*16 + 8.
  int px0 = static_cast<int>((min_x - kSub / 2 + kSub - 1) / kSub);
  int px1 = static_cast<int>((max_x - kSub / 2) / kSub);
  int py0 = static_cast<int>((min_y - kSub / 2 + kSub - 1) / kSub);
  int py1 = static_cast<int>((max_y - kSub / 2) / kSub);
  if (min_x - kSub / 2 < 0) px0 = 0;
  if (min_y - kSub / 2 < 0) py0 = 0;
  px0 = std::max(px0, 0);
  py0 = std::max(py0, 0);
  px1 = std::min(px1, width - 1);
  py1 = std::min(py1, height - 1);
  if (px0 > px1 || py0 > py1) return;
  const double inv_area = 1.0 / static_cast<double>(area);
  for (int py = py0; py <= py1; ++py) {
    const std::int64_t sy = static_cast<std::int64_t>(py) * kSub + kSub / 2;
    for (int px = px0; px <= px1; ++px) {
      const std::int64_t sx = static_cast<std::int64_t>(px) * kSub + kSub / 2;
      const std::int64_t w0 = edge(b, c, sx, sy);
      const std::int64_t w1 = edge(c, a, sx, sy);
      const std::int64_t w2 = edge(a, b, sx, sy);
      if (w0 + b0 < 0 || w1 + b1 < 0 || w2 + b2 < 0) continue;
      plot(px, py, static_cast<double>(w0) * inv_area, static_cast<double>(w1) * inv_area,
           static_cast<double>(w2) * inv_area);
    }
  }
}

struct Projector {
  double cs = 1, sn = 0, ppu = 1, fx = 0, fy = 0, cam = 0, look = 0;
  explicit Projector(const RasterFrame& f) {
    const double r = f.yaw_deg * kPi / 180.0;
    cs = std::cos(r);
    sn = std::sin(r);
    ppu = f.px_per_unit;
    fx = f.floor_x;
    fy = f.floor_y;
    cam = f.camera_distance;
    look = f.look_y;
  }
  ScreenVertex project(const float* v) const {
    const double x = v[0], y = v[1], z = v[2];
    ScreenVertex s;
    const double xr = x * cs - z * sn;
    const double depth = x * sn + z * cs;
    double k = 1.0;
    if (cam > 0) k = cam / std::max(0.05, cam - depth);
    const double sx = fx + xr * ppu * k;
    const double sy = fy - (look + (y - look) * k) * ppu;
    s.x = static_cast<std::int64_t>(std::llround(sx * kSub));
    s.y = static_cast<std::int64_t>(std::llround(sy * kSub));
    s.depth = static_cast<float>(depth);
    return s;
  }
};

std::uint8_t to_srgb8(double linear) {
  const double c = std::clamp(linear, 0.0, 1.0);
  const double s = c <= 0.0031308 ? 12.92 * c : 1.055 * std::pow(c, 1.0 / 2.4) - 0.055;
  return static_cast<std::uint8_t>(std::lround(s * 255.0));
}

std::uint32_t blend(std::uint32_t under, std::uint32_t over, double alpha) {
  const double a = std::clamp(alpha, 0.0, 1.0);
  std::uint32_t out = 0xff000000u;
  for (int shift = 0; shift <= 16; shift += 8) {
    const double u = (under >> shift) & 0xffu, o = (over >> shift) & 0xffu;
    out |= static_cast<std::uint32_t>(std::lround(u + (o - u) * a)) << shift;
  }
  return out;
}

}  // namespace

double view_yaw_degrees(FigureView view) {
  switch (view) {
    case FigureView::Front: return 0.0;
    case FigureView::Side: return 90.0;
    case FigureView::Back: return 180.0;
    case FigureView::ThreeQuarterLeft: return 45.0;
    case FigureView::ThreeQuarterRight: return -45.0;
  }
  return 0.0;
}

const char* view_name(FigureView view) {
  switch (view) {
    case FigureView::Front: return "front";
    case FigureView::Side: return "side";
    case FigureView::Back: return "back";
    case FigureView::ThreeQuarterLeft: return "three-quarter left";
    case FigureView::ThreeQuarterRight: return "three-quarter right";
  }
  return "?";
}

double RasterFrame::perspective(double x, double z) const {
  if (camera_distance <= 0) return 1.0;
  const double r = yaw_deg * kPi / 180.0;
  const double depth = x * std::sin(r) + z * std::cos(r);
  return camera_distance / std::max(0.05, camera_distance - depth);
}

double RasterFrame::screen_x(double x, double z) const {
  const double r = yaw_deg * kPi / 180.0;
  return floor_x + (x * std::cos(r) - z * std::sin(r)) * px_per_unit * perspective(x, z);
}

double RasterFrame::screen_y(double x, double y, double z) const {
  const double k = perspective(x, z);
  return floor_y - (look_y + (y - look_y) * k) * px_per_unit;
}

RasterFrame fit_frame(int width, int height, const FigureMesh& original, double yaw_deg,
                      double headroom, int margin_px, int left_px, int right_px) {
  RasterFrame f;
  f.width = std::max(1, width);
  f.height = std::max(1, height);
  f.yaw_deg = yaw_deg;
  const double h = original.height > 0 ? original.height : 1.0;
  double radius = original.radius;
  if (radius <= 0) {
    for (double x : {original.min_x, original.max_x}) {
      for (double z : {original.min_z, original.max_z}) radius = std::max(radius, std::hypot(x, z));
    }
  }
  if (radius <= 0) radius = 0.25 * h;
  const double usable_h = std::max(1.0, static_cast<double>(f.height - 2 * margin_px));
  const double usable_w = std::max(1.0, static_cast<double>(f.width - 2 * margin_px - left_px - right_px));
  // Height gets the headroom (the height slider); across, the turn radius is already the
  // widest point in any view (an arm, a tail), well outside the torso bands a width slider moves.
  f.px_per_unit = std::min(usable_h / (h * headroom), usable_w / (2 * radius));
  f.floor_x = left_px + margin_px + usable_w / 2.0;
  f.floor_y = f.height - margin_px;
  f.look_y = 0.5 * h;
  return f;
}

std::vector<std::uint8_t> render_silhouette(const FigureMesh& figure, const RasterFrame& frame) {
  const int w = std::max(1, frame.width), h = std::max(1, frame.height);
  std::vector<std::uint8_t> mask(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 0);
  const Projector proj(frame);
  const std::size_t tris = figure.positions.size() / 9;
  for (std::size_t t = 0; t < tris; ++t) {
    const float* v = figure.positions.data() + t * 9;
    raster_triangle(proj.project(v), proj.project(v + 3), proj.project(v + 6), w, h,
                    [&](int px, int py, double, double, double) {
                      mask[static_cast<std::size_t>(py) * static_cast<std::size_t>(w) + static_cast<std::size_t>(px)] = 1;
                    });
  }
  return mask;
}

FigureImage render_figure(const FigureMesh* figure, const std::vector<std::uint8_t>* ghost_mask,
                          const RasterFrame& frame, const RenderOptions& options) {
  FigureImage img;
  img.width = std::max(1, frame.width);
  img.height = std::max(1, frame.height);
  const std::size_t n = static_cast<std::size_t>(img.width) * static_cast<std::size_t>(img.height);
  img.argb.assign(n, options.background);
  const bool ghost = options.ghost && ghost_mask && ghost_mask->size() == n;
  if (ghost) {
    for (std::size_t i = 0; i < n; ++i) {
      if ((*ghost_mask)[i]) img.argb[i] = blend(options.background, options.ghost_colour, options.ghost_opacity);
    }
  }

  if (figure) {
    std::vector<float> depth(n, -std::numeric_limits<float>::infinity());
    const Projector proj(frame);
    // Light from the upper left, slightly toward the camera (view space: x right, y up,
    // z toward the camera). A47 presets change the direction; Default keeps the M1 light.
    double lx = -0.45, ly = 0.55, lz = 0.70;
    if (options.light == LightPreset::NeutralFlat) {
      lx = 0.0;
      ly = 0.15;
      lz = 1.0;
    } else if (options.light == LightPreset::TopDown) {
      lx = 0.0;
      ly = 1.0;
      lz = 0.15;
    } else if (options.light == LightPreset::Rim) {
      lx = 0.85;
      ly = 0.20;
      lz = -0.45;
    }
    const double ll = std::sqrt(lx * lx + ly * ly + lz * lz);
    const std::size_t tris = figure->positions.size() / 9;
    for (std::size_t t = 0; t < tris; ++t) {
      const float* v = figure->positions.data() + t * 9;
      const ScreenVertex a = proj.project(v), b = proj.project(v + 3), c = proj.project(v + 6);
      // Flat normal in view space.
      const double ux = v[3] - v[0], uy = v[4] - v[1], uz = v[5] - v[2];
      const double wx = v[6] - v[0], wy = v[7] - v[1], wz = v[8] - v[2];
      double nx = uy * wz - uz * wy, ny = uz * wx - ux * wz, nz = ux * wy - uy * wx;
      const double nl = std::sqrt(nx * nx + ny * ny + nz * nz);
      if (nl <= 0) continue;
      nx /= nl;
      ny /= nl;
      nz /= nl;
      const double vx = nx * proj.cs - nz * proj.sn, vz = nx * proj.sn + nz * proj.cs;
      const double lambert = std::abs(vx * lx + ny * ly + vz * lz) / ll;
      double k = 0.22 + 0.78 * lambert;
      if (options.light == LightPreset::NeutralFlat) k = 0.92;
      if (options.light == LightPreset::Cel) k = lambert > 0.45 ? 0.95 : 0.38;
      if (options.wire) k = 1.0;
      const std::size_t mi = t < figure->tri_material.size() ? figure->tri_material[t] : 0;
      const std::array<float, 3> base = mi < figure->colours.size() ? figure->colours[mi]
                                                                    : std::array<float, 3>{0.8f, 0.8f, 0.8f};
      const std::uint32_t colour = 0xff000000u |
                                   (static_cast<std::uint32_t>(to_srgb8(base[0] * options.tint[0] * k)) << 16) |
                                   (static_cast<std::uint32_t>(to_srgb8(base[1] * options.tint[1] * k)) << 8) |
                                   static_cast<std::uint32_t>(to_srgb8(base[2] * options.tint[2] * k));
      raster_triangle(a, b, c, img.width, img.height, [&](int px, int py, double w0, double w1, double w2) {
        const std::size_t i = static_cast<std::size_t>(py) * static_cast<std::size_t>(img.width) + static_cast<std::size_t>(px);
        const float d = static_cast<float>(w0 * a.depth + w1 * b.depth + w2 * c.depth);
        if (d <= depth[i]) return;
        if (depth[i] == -std::numeric_limits<float>::infinity()) ++img.covered;
        depth[i] = d;
        img.argb[i] = colour;
      });
    }
  }

  if (ghost) {
    // Outline: ghost pixels with an uncovered 4-neighbour.
    const auto& m = *ghost_mask;
    const int w = img.width, h = img.height;
    for (int y = 0; y < h; ++y) {
      for (int x = 0; x < w; ++x) {
        const std::size_t i = static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x);
        if (!m[i]) continue;
        const bool edge = x == 0 || y == 0 || x == w - 1 || y == h - 1 || !m[i - 1] || !m[i + 1] ||
                          !m[i - static_cast<std::size_t>(w)] || !m[i + static_cast<std::size_t>(w)];
        if (edge) img.argb[i] = blend(img.argb[i], options.ghost_colour, 0.9);
      }
    }
  }
  return img;
}

}  // namespace rp::dashboard::figure_lab
