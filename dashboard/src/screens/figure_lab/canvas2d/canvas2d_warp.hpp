#pragma once
// Figure Lab 2D canvas, Qt-free: the warp preview and the alpha edge fit, on raw 32-bit pixel
// buffers so they can be tested without Qt. The widget hands QImage bits (Format_ARGB32 or
// Format_ARGB32_Premultiplied, both 0xAARRGGBB per pixel) to these.
//
// The warp samples the source per destination pixel through unapply_image. unapply_image is
// linear in x along a destination row (the factor depends only on the source row), so the
// factor is computed once per row (warp_row) and each pixel is a multiply-add.

#include <cstdint>
#include <optional>

#include "screens/figure_lab/core/figure_profile.hpp"

namespace rp::dashboard::figure_lab {

// For one destination row: the source row it samples, and src_x = centre_x + (dest_x -
// centre_x) * inv_k. Agrees with unapply_image for every x on that row.
struct RowWarp {
  double src_y = 0;
  double inv_k = 1;
};
RowWarp warp_row(const FigureProfile& profile, const ImageFrame& frame, double dest_y, bool side);

struct PixelBuffer {
  const std::uint32_t* pixels = nullptr;
  int width = 0;
  int height = 0;
  int stride = 0;  // in pixels (QImage::bytesPerLine() / 4)
};
struct MutablePixelBuffer {
  std::uint32_t* pixels = nullptr;
  int width = 0;
  int height = 0;
  int stride = 0;
  // Extra destination pixels outside the source rectangle, in preview pixels.
  int gutter = 0;  // on both sides
  int headroom = 0;
};

enum class Sampling { Nearest, Bilinear };

// Renders `src` warped through `profile` into `dst`. `dst` may be smaller than `src` (a
// preview): its pixel (x, y) stands for source position ((x + 0.5) / scale - 0.5, ...) with
// scale = unpadded destination width / src.width. Samples outside the source are transparent (0). Bilinear
// interpolates each 8-bit channel separately, which is right for premultiplied pixels.
void warp_pixels(const PixelBuffer& src, const MutablePixelBuffer& dst,
                 const FigureProfile& profile, const ImageFrame& frame, bool side,
                 Sampling sampling);

// Solid spans of one image row: a run of pixels whose alpha is at least `threshold`.
struct AlphaRowFit {
  std::optional<double> left;   // x of the left edge of the run under centre_x (pixel edge)
  std::optional<double> right;  // x of the right edge (one past the last solid pixel)
  int spans = 0;                // solid runs on the whole row
};
// Takes the run that contains centre_x on `row`; when centre_x is transparent there is no
// fit (left/right unset) but `spans` still counts. Alpha is the top byte of each pixel.
AlphaRowFit fit_edges_from_alpha(const PixelBuffer& image, int row, double centre_x,
                                 int threshold = 128);

// True when any pixel of the buffer is less than fully opaque.
bool has_transparency(const PixelBuffer& image);

}  // namespace rp::dashboard::figure_lab
