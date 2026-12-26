#pragma once
// Figure Lab 3D: a horizontal cut through a figure mesh. Qt-free.
//
// The plane y = const meets each triangle in a segment. The segments are drawn into a fine
// grid over the cut (cell = 1/500 of the figure height), the grid is flood-filled from its
// border, and every cell the fill cannot reach is solid. Solid cells that touch form parts.
// This gives the union of nested shells (a coat over a body is one part, not three) and
// keeps arms, hair and props apart from the body when there is a gap between them.
//
//   - the body is the part at the centre line (x = 0, z = 0), or failing that the largest part
//     whose x range holds x = 0;
//   - parts beside the body (no x overlap with it) are arms or props: the cut then has more
//     than one solid span along x;
//   - parts that overlap the body in x but not in z are behind or in front (hair, a cape, a
//     rifle on the back).
// Width and depth are given for the body alone and for the whole cut (the envelope).

#include <optional>
#include <vector>

#include "screens/figure_lab/view3d/figure_mesh.hpp"

namespace rp::dashboard::figure_lab {

struct SliceSegment {
  double x0 = 0, z0 = 0, x1 = 0, z1 = 0;
};

struct SlicePart {
  double min_x = 0, max_x = 0, min_z = 0, max_z = 0;
  double area = 0;  // units squared
  double width() const { return max_x - min_x; }
  double depth() const { return max_z - min_z; }
};

struct FigureSlice {
  double y = 0;
  std::vector<SliceSegment> segments;
  // Envelope: every segment.
  double min_x = 0, max_x = 0, min_z = 0, max_z = 0;
  std::vector<SlicePart> parts;  // solid parts above the size floor, largest first
  int body = -1;                 // index into parts; -1 when no body was found
  int spans = 0;                 // solid spans along x (parts' x ranges merged)
  int beside = 0;                // parts beside the body (arms, props)
  int behind = 0;                // parts behind or in front of the body (hair, capes)
  // Angle of the body's long axis from the x axis, in degrees (-90..90), when the cut is
  // clearly wider one way than the other (variance ratio above 1.8); 0 means the figure
  // faces front (or back).
  std::optional<double> facing_deg;
  double elongation = 0;  // the body's variance ratio along its long and short axes

  bool empty() const { return segments.empty(); }
  double width() const { return empty() ? 0 : max_x - min_x; }
  double depth() const { return empty() ? 0 : max_z - min_z; }
  bool has_body() const { return body >= 0 && body < static_cast<int>(parts.size()); }
  double body_width() const { return has_body() ? parts[static_cast<std::size_t>(body)].width() : 0; }
  double body_depth() const { return has_body() ? parts[static_cast<std::size_t>(body)].depth() : 0; }
};

// Raw plane intersections and bounds, before the approximate occupancy grid.
FigureSlice intersect_plane(const FigureMesh& figure, double y);

// Cuts `figure` at height y (figure units). `reference_height` sets the grid cell and the
// size floor for parts; 0 uses the figure's own height.
FigureSlice slice_figure(const FigureMesh& figure, double y, double reference_height = 0);

// Which way the figure faces, from its shoulder and hip cuts (50-54 % and 70-78 % of
// height): the facing of the most elongated of them. nullopt when none is clearly longer
// one way. 0 = faces front or back.
std::optional<double> figure_facing(const FigureMesh& figure, double reference_height = 0);

}  // namespace rp::dashboard::figure_lab
