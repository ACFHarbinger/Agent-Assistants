#pragma once

#include "screens/figure_lab/view3d/anatomy.hpp"

namespace rp::dashboard::figure_lab {

// In the GLB world frame, origin is the torso centre at the bottom of the
// untrimmed mesh. FigureMesh vertices themselves are relative to that point.
struct ProportionEdit {
  FigureProfile profile;
  Point3 origin;
  double sole = 0;
  double span = 0;
  double torso_radius = 0;

  bool valid() const;
  BandScale local_scale(double x, double y) const;
  Point3 figure_point(Point3 p) const;
  Point3 world_point(Point3 p) const;
};

// Reuse the exact scale and placed lines from the lineup. Unmeasured bands
// retain movable profile guides, without claiming anatomical measurements.
ProportionEdit edit_frame(const FigureMesh& source, const Anatomy& ruler, const AnatomyMarks& marks);
FigureMesh deform_figure(const FigureMesh& source, const ProportionEdit& edit);
Anatomy preview_report(const FigureMesh& preview, const Anatomy& original,
                       const ProportionEdit& edit);

}  // namespace rp::dashboard::figure_lab
