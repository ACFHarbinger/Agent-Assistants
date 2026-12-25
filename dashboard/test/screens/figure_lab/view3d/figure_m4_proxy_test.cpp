// Qt-free ctest for M4 proxy body, bench v2, lighting presets and wire vs texture spans.

#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>

#include "screens/figure_lab/core/m4.hpp"
#include "screens/figure_lab/view3d/figure_bench.hpp"
#include "screens/figure_lab/view3d/figure_mesh.hpp"
#include "screens/figure_lab/view3d/figure_proxy.hpp"
#include "screens/figure_lab/view3d/figure_raster.hpp"
#include "synthetic_figure.hpp"

using namespace rp::dashboard::figure_lab;

namespace {

int g_failures = 0;

void expect(bool cond, const std::string& msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    ++g_failures;
  }
}

}  // namespace

int main() {
  MeasuredSpans measured;
  measured.height = 1.7;
  measured.bust_w = 0.32;
  measured.bust_d = 0.24;
  measured.waist_w = 0.26;
  measured.waist_d = 0.19;
  measured.hip_w = 0.34;
  measured.hip_d = 0.23;
  measured.shoulder_w = 0.37;
  measured.unit = "units";

  const ProxyBody stand = build_proxy_body(measured, ProxyPose::Stand);
  expect(!stand.mesh.empty(), "proxy builds from measured height and bands");
  expect(stand.fit.fitted, "proxy fit ran");
  expect(stand.fit.licence.find("hand-made") != std::string::npos, "proxy licence is hand-made");

  MeasuredSpans no_height;
  const ProxyBody missing = build_proxy_body(no_height);
  expect(missing.mesh.empty(), "no height: no proxy mesh");
  expect(missing.note.find("not measured") != std::string::npos, "missing height named");

  const ProxyBody hip = build_proxy_body(measured, ProxyPose::HipShift);
  const ProxyBody arms = build_proxy_body(measured, ProxyPose::ArmsOut);
  const BenchReport v2 = run_measure_bench_v2(stand.mesh, hip.mesh, arms.mesh);
  expect(!v2.rows.empty(), "bench v2 has rows");
  bool saw_pose = false;
  for (const BenchRow& row : v2.rows) {
    if (row.condition.find("hip-shift") != std::string::npos) saw_pose = true;
  }
  expect(saw_pose, "bench v2 includes a proxy pose");

  const FigureMesh man = figure_from_triangles(figlab_test::mannequin(1.7));
  FigureProfile edit;
  edit.band(Band::Hips).width = 1.06;
  const FigureMesh caged = cage_onto_mesh(man, stand.mesh, apply_profile(stand.mesh, edit));
  expect(!caged.empty(), "CPU cage returns a mesh");

  RasterFrame frame = fit_frame(160, 240, man, 0);
  RenderOptions flat;
  flat.light = LightPreset::NeutralFlat;
  flat.ghost = false;
  const FigureImage a = render_figure(&man, nullptr, frame, flat);
  RenderOptions cel;
  cel.light = LightPreset::Cel;
  cel.ghost = false;
  const FigureImage b = render_figure(&man, nullptr, frame, cel);
  expect(a.covered > 0 && b.covered > 0, "lighting presets still cover the figure");
  expect(a.argb != b.argb, "cel lighting differs from flat");

  auto span_of = [](const FigureMesh& mesh, bool wire) {
    RasterFrame f = fit_frame(120, 180, mesh, 0, 1.15, 4, 0, 0);
    RenderOptions opt;
    opt.ghost = false;
    opt.wire = wire;
    const FigureImage img = render_figure(&mesh, nullptr, f, opt);
    const int y = std::clamp(static_cast<int>(std::lround(f.screen_y(0.62 * mesh.height))), 0, f.height - 1);
    int lo = f.width, hi = -1;
    for (int x = 0; x < f.width; ++x) {
      const std::uint32_t p = img.argb[static_cast<std::size_t>(y) * static_cast<std::size_t>(f.width) +
                                      static_cast<std::size_t>(x)];
      if (p != opt.background) {
        lo = std::min(lo, x);
        hi = std::max(hi, x);
      }
    }
    if (hi < lo || f.px_per_unit <= 0) return 0.0;
    return (hi - lo + 1) / f.px_per_unit;
  };
  const double wire = span_of(man, true);
  const double tex = span_of(man, false);
  const SpanGap gap = wire_vs_texture(wire, tex, true);
  expect(gap.gap.has_value(), "wire and texture spans measured on the mannequin");

  if (g_failures) {
    std::cerr << g_failures << " failure(s)\n";
    return 1;
  }
  std::cout << "figure_lab_m4_proxy_tests ok\n";
  return 0;
}
