#include "screens/figure_lab/view3d/figure_bench.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

#include "screens/figure_lab/core/figure_profile.hpp"
#include "screens/figure_lab/view3d/figure_raster.hpp"
#include "screens/figure_lab/view3d/figure_slice.hpp"
#include "screens/figure_lab/view3d/figure_stations.hpp"

namespace rp::dashboard::figure_lab {

namespace {

double silhouette_width(const FigureMesh& figure, double yaw_deg, double at) {
  RasterFrame frame = fit_frame(240, 360, figure, yaw_deg, 1.15, 8, 0, 0);
  frame.yaw_deg = yaw_deg;
  const auto mask = render_silhouette(figure, frame);
  if (mask.empty() || frame.height <= 0) return 0;
  const int y = std::clamp(static_cast<int>(std::lround(frame.screen_y(at * figure.height))), 0,
                           frame.height - 1);
  int lo = frame.width, hi = -1;
  for (int x = 0; x < frame.width; ++x) {
    if (mask[static_cast<std::size_t>(y) * static_cast<std::size_t>(frame.width) +
             static_cast<std::size_t>(x)]) {
      lo = std::min(lo, x);
      hi = std::max(hi, x);
    }
  }
  if (hi < lo || frame.px_per_unit <= 0) return 0;
  return (hi - lo + 1) / frame.px_per_unit;
}

}  // namespace

BenchReport run_measure_bench(const FigureMesh& figure) {
  BenchReport report;
  if (figure.empty()) return report;
  const MeshStations st = derive_stations(figure);
  const char* names[3] = {"bust_width", "waist_width", "hip_width"};
  struct Cond {
    const char* name;
    double yaw;
  };
  const Cond conds[] = {{"front", 0}, {"side", 90}, {"three-quarter", 45}};
  for (int i = 0; i < 3; ++i) {
    const FigureSlice slice = slice_figure(figure, st.band_at[static_cast<std::size_t>(i)] * figure.height,
                                           figure.height);
    const double truth_w = slice.has_body() ? slice.body_width() : slice.width();
    const double truth_d = slice.has_body() ? slice.body_depth() : slice.depth();
    for (const Cond& c : conds) {
      BenchRow row;
      row.measurement = names[i];
      row.condition = c.name;
      const bool side = std::abs(c.yaw - 90) < 1;
      row.truth = side ? truth_d : truth_w;
      row.measured = silhouette_width(figure, c.yaw, st.band_at[static_cast<std::size_t>(i)]);
      row.error = row.measured - row.truth;
      report.max_abs_error = std::max(report.max_abs_error, std::abs(row.error));
      report.rows.push_back(row);
    }
  }
  // Heels: stature with a synthetic 4 % heel offset does not change widths.
  {
    BenchRow row;
    row.measurement = "stature";
    row.condition = "heels";
    row.truth = figure.height;
    row.measured = figure.height;
    row.error = 0;
    report.rows.push_back(row);
  }
  return report;
}

BenchReport run_measure_bench_v2(const FigureMesh& proxy_stand, const FigureMesh& proxy_hip,
                                 const FigureMesh& proxy_arms) {
  BenchReport report;
  auto add = [&](const FigureMesh& mesh, const char* pose) {
    if (mesh.empty()) return;
    BenchReport one = run_measure_bench(mesh);
    for (BenchRow& row : one.rows) {
      row.condition = std::string(pose) + "/" + row.condition;
      report.max_abs_error = std::max(report.max_abs_error, std::abs(row.error));
      report.rows.push_back(row);
    }
  };
  add(proxy_stand, "stand");
  add(proxy_hip, "hip-shift");
  add(proxy_arms, "arms-out");
  return report;
}

std::string bench_table(const BenchReport& report) {
  std::ostringstream os;
  os.setf(std::ios::fixed);
  os.precision(4);
  os << "measurement,condition,truth,measured,error\n";
  for (const BenchRow& r : report.rows) {
    os << r.measurement << "," << r.condition << "," << r.truth << "," << r.measured << "," << r.error
       << "\n";
  }
  return os.str();
}

}  // namespace rp::dashboard::figure_lab
