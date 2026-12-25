#pragma once
// Figure Lab 3D: a small CPU rasteriser for figure meshes. Qt-free, so it runs in offscreen
// tests and needs no GPU.
//
// Orthographic views turn the figure about its centre line (y axis) by a yaw angle:
//   screen x = x cos(yaw) - z sin(yaw)        depth toward the camera = x sin(yaw) + z cos(yaw)
// Front is yaw 0 (camera on +z, the glTF facing), side is 90 (camera on +x), back is 180, and
// the three-quarter views are +-45. Triangles are drawn with a z-buffer and flat Lambert
// shading from their base colour (no back-face culling: skirts and capes are open sheets).
// Vertices snap to 1/16 px and a top-left rule decides shared edges, so a 300k-triangle mesh
// whose triangles are mostly smaller than a pixel shows no pinholes.
//
// The original mesh is drawn as a ghost: a translucent silhouette under the adjusted figure
// and its outline over it, so a change shows on both sides of the old edge.

#include <array>
#include <cstdint>
#include <vector>

#include "screens/figure_lab/view3d/figure_mesh.hpp"

namespace rp::dashboard::figure_lab {

enum class FigureView { Front = 0, Side = 1, Back = 2, ThreeQuarterLeft = 3, ThreeQuarterRight = 4 };
double view_yaw_degrees(FigureView view);  // 0, 90, 180, 45, -45
const char* view_name(FigureView view);    // "front", "side", "back", "three-quarter left", ...

struct RasterFrame {
  int width = 0;
  int height = 0;
  double px_per_unit = 1;
  double floor_x = 0;  // screen position of the figure's floor centre (0, 0, 0)
  double floor_y = 0;
  double yaw_deg = 0;
  double camera_distance = 0;  // 0: orthographic (A13 measuring). Else A43 focal length.
  double look_y = 0;           // look-at height for perspective

  double perspective(double x, double z) const;
  double screen_x(double x, double z) const;
  double screen_y(double y) const { return screen_y(0, y, 0); }
  double screen_y(double x, double y, double z) const;
};

// A frame that fits `original` with room for edits: `headroom` times its height, and its
// turn radius (the furthest vertex from the centre line) across. The scale does not depend on the yaw, so switching views keeps it.
// `left_px` is kept free on the left for the ruler, `right_px` on the right for labels.
RasterFrame fit_frame(int width, int height, const FigureMesh& original, double yaw_deg,
                      double headroom = 1.15, int margin_px = 20, int left_px = 64, int right_px = 0);

enum class LightPreset { Default = 0, NeutralFlat = 1, TopDown = 2, Rim = 3, Cel = 4 };

struct RenderOptions {
  std::uint32_t background = 0xff1b1d22;  // ARGB
  bool ghost = true;
  double ghost_opacity = 0.35;
  std::uint32_t ghost_colour = 0xff58c4f0;
  std::array<float, 3> tint{0.88f, 0.80f, 0.72f};  // clay, multiplied with base colours
  LightPreset light = LightPreset::Default;
  bool wire = false;  // A23: geometry span without texture shading
};

struct FigureImage {
  int width = 0;
  int height = 0;
  std::vector<std::uint32_t> argb;  // opaque 0xAARRGGBB, row-major
  int covered = 0;                  // pixels of the adjusted figure
};

// Coverage of `figure` in `frame` (1 where any triangle covers the pixel centre).
std::vector<std::uint8_t> render_silhouette(const FigureMesh& figure, const RasterFrame& frame);

// The full picture: background, ghost silhouette (if given and enabled), the shaded figure,
// then the ghost outline. `figure` may be null (ghost only); `ghost_mask` may be null.
FigureImage render_figure(const FigureMesh* figure, const std::vector<std::uint8_t>* ghost_mask,
                          const RasterFrame& frame, const RenderOptions& options);

}  // namespace rp::dashboard::figure_lab
