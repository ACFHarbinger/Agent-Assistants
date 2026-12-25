#pragma once
// Figure Lab M4 A36: a hand-made procedural proxy body. No third-party mesh.
// Built only from measured spans. Missing marks stay missing. Qt-free. CPU only.

#include <string>
#include <vector>

#include "screens/figure_lab/core/figure_profile.hpp"
#include "screens/figure_lab/core/m4.hpp"
#include "screens/figure_lab/view3d/figure_mesh.hpp"

namespace rp::dashboard::figure_lab {

enum class ProxyPose { Stand, HipShift, ArmsOut };

const char* proxy_pose_name(ProxyPose pose);

struct ProxyBody {
  FigureMesh mesh;
  MeasuredSpans fitted_from;
  MeasuredSpans read_back;
  ProxyFitNote fit;
  ProxyPose pose = ProxyPose::Stand;
  std::string note;
};

// Builds a stacked-ellipse proxy. Empty mesh when height is not measured.
ProxyBody build_proxy_body(const MeasuredSpans& measured, ProxyPose pose = ProxyPose::Stand);

// Reads bust/waist/hip spans back from the proxy mesh slices.
MeasuredSpans measure_proxy(const FigureMesh& mesh);

// CPU cage: scale the character mesh by the proxy's local width/depth change.
// Blender Surface Deform is not run.
FigureMesh cage_onto_mesh(const FigureMesh& character, const FigureMesh& proxy_before,
                          const FigureMesh& proxy_after);

}  // namespace rp::dashboard::figure_lab
