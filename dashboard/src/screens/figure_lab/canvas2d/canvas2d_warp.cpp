#include "screens/figure_lab/canvas2d/canvas2d_warp.hpp"

#include <algorithm>
#include <cmath>

namespace rp::dashboard::figure_lab {

// Coordinates are continuous: pixel i covers [i, i + 1) and its centre is i + 0.5, the same
// convention as the landmark rows and edge handles.

RowWarp warp_row(const FigureProfile& profile, const ImageFrame& frame, double dest_y,
                 bool side) {
  const double hs = profile.height_scale > 1e-6 ? profile.height_scale : 1e-6;
  RowWarp rw;
  rw.src_y = frame.floor_y - (frame.floor_y - dest_y) / hs;
  const double h = frame.floor_y - frame.crown_y;
  double k = 1.0;
  if (h > 0) {
    const BandScale s = scale_at(profile, (frame.floor_y - rw.src_y) / h);
    k = side ? s.depth : s.width;
  }
  const double safe_k = std::abs(k) > 1e-6 ? k : 1e-6;
  rw.inv_k = 1.0 / safe_k;
  return rw;
}

namespace {

inline std::uint32_t pixel_at(const PixelBuffer& src, int x, int y) {
  if (x < 0 || y < 0 || x >= src.width || y >= src.height) return 0;
  return src.pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(src.stride) +
                    static_cast<std::size_t>(x)];
}

// Every sample outside [-1, size + 1] is transparent in both samplers. Checking that as a
// double before any cast keeps a huge coordinate (a band factor near 0 gives inv_k up to 1e6)
// from overflowing int, which is undefined. NaN fails the check too.
inline bool far_outside(const PixelBuffer& src, double x, double y) {
  return !(x >= -1.0 && x <= src.width + 1.0 && y >= -1.0 && y <= src.height + 1.0);
}

inline std::uint32_t sample_nearest(const PixelBuffer& src, double x, double y) {
  if (far_outside(src, x, y)) return 0;
  return pixel_at(src, static_cast<int>(std::floor(x)), static_cast<int>(std::floor(y)));
}

inline std::uint32_t sample_bilinear(const PixelBuffer& src, double x, double y) {
  if (far_outside(src, x, y)) return 0;
  // Pixel centres sit at i + 0.5.
  const double px = x - 0.5;
  const double py = y - 0.5;
  const double fx0 = std::floor(px);
  const double fy0 = std::floor(py);
  const int x0 = static_cast<int>(fx0);
  const int y0 = static_cast<int>(fy0);
  const double fx = px - fx0;
  const double fy = py - fy0;
  if (x0 + 1 < 0 || y0 + 1 < 0 || x0 >= src.width || y0 >= src.height) return 0;
  const std::uint32_t p00 = pixel_at(src, x0, y0);
  const std::uint32_t p10 = pixel_at(src, x0 + 1, y0);
  const std::uint32_t p01 = pixel_at(src, x0, y0 + 1);
  const std::uint32_t p11 = pixel_at(src, x0 + 1, y0 + 1);
  const double w00 = (1 - fx) * (1 - fy);
  const double w10 = fx * (1 - fy);
  const double w01 = (1 - fx) * fy;
  const double w11 = fx * fy;
  std::uint32_t out = 0;
  for (int shift = 0; shift < 32; shift += 8) {
    const double c = w00 * ((p00 >> shift) & 0xFFu) + w10 * ((p10 >> shift) & 0xFFu) +
                     w01 * ((p01 >> shift) & 0xFFu) + w11 * ((p11 >> shift) & 0xFFu);
    const auto v = static_cast<std::uint32_t>(std::clamp(std::lround(c), 0L, 255L));
    out |= v << shift;
  }
  return out;
}

}  // namespace

void warp_pixels(const PixelBuffer& src, const MutablePixelBuffer& dst,
                 const FigureProfile& profile, const ImageFrame& frame, bool side,
                 Sampling sampling) {
  if (!src.pixels || !dst.pixels || src.width <= 0 || src.height <= 0 || dst.width <= 0 ||
      dst.height <= 0) {
    return;
  }
  if (dst.gutter < 0 || dst.gutter > (dst.width - 1) / 2 ||
      dst.headroom < 0 || dst.headroom >= dst.height) return;
  const double sx = static_cast<double>(dst.width - 2 * dst.gutter) / src.width;
  const double sy = static_cast<double>(dst.height - dst.headroom) / src.height;
  for (int y = 0; y < dst.height; ++y) {
    std::uint32_t* row =
        dst.pixels + static_cast<std::size_t>(y) * static_cast<std::size_t>(dst.stride);
    const double dest_y = (y - dst.headroom + 0.5) / sy;
    const RowWarp rw = warp_row(profile, frame, dest_y, side);
    for (int x = 0; x < dst.width; ++x) {
      const double dest_x = (x - dst.gutter + 0.5) / sx;
      const double src_x = frame.centre_x + (dest_x - frame.centre_x) * rw.inv_k;
      row[x] = sampling == Sampling::Nearest ? sample_nearest(src, src_x, rw.src_y)
                                             : sample_bilinear(src, src_x, rw.src_y);
    }
  }
}

AlphaRowFit fit_edges_from_alpha(const PixelBuffer& image, int row, double centre_x,
                                 int threshold) {
  AlphaRowFit fit;
  if (!image.pixels || row < 0 || row >= image.height || image.width <= 0) return fit;
  const std::uint32_t* line =
      image.pixels + static_cast<std::size_t>(row) * static_cast<std::size_t>(image.stride);
  const int centre = static_cast<int>(std::floor(centre_x));
  const auto solid = [&](int x) { return static_cast<int>((line[x] >> 24) & 0xFFu) >= threshold; };
  int x = 0;
  while (x < image.width) {
    if (!solid(x)) {
      ++x;
      continue;
    }
    const int start = x;
    while (x < image.width && solid(x)) ++x;
    ++fit.spans;
    if (centre >= start && centre < x) {
      fit.left = start;
      fit.right = x;
    }
  }
  return fit;
}

bool has_transparency(const PixelBuffer& image) {
  if (!image.pixels) return false;
  for (int y = 0; y < image.height; ++y) {
    const std::uint32_t* line =
        image.pixels + static_cast<std::size_t>(y) * static_cast<std::size_t>(image.stride);
    for (int x = 0; x < image.width; ++x) {
      if ((line[x] >> 24) != 0xFFu) return true;
    }
  }
  return false;
}

}  // namespace rp::dashboard::figure_lab
