#pragma once
// Figure Lab M2 A17: CPU measurement bench v1. Synthetic or loaded GLBs whose widths and
// depths are known are rendered on the CPU; the 2D silhouette is measured against that
// truth. Qt-free. No GPU.

#include <string>
#include <vector>

#include "screens/figure_lab/view3d/figure_mesh.hpp"

namespace rp::dashboard::figure_lab {

struct BenchRow {
  std::string measurement;  // "bust_width", "waist_width", "hip_width"
  std::string condition;    // "front", "side", "three-quarter", "heels", "parts hidden"
  double truth = 0;
  double measured = 0;
  double error = 0;  // measured - truth, in the mesh units
};

struct BenchReport {
  std::vector<BenchRow> rows;
  double max_abs_error = 0;
};

// Ground-truth widths from mesh slices, then CPU orthographic silhouettes at several yaws.
BenchReport run_measure_bench(const FigureMesh& figure);

// M4 A17 v2: the same bench on a proxy body in stand, hip-shift and arms-out poses.
// Missing proxy (no measured height) returns an empty report.
BenchReport run_measure_bench_v2(const FigureMesh& proxy_stand, const FigureMesh& proxy_hip,
                                 const FigureMesh& proxy_arms);

std::string bench_table(const BenchReport& report);

}  // namespace rp::dashboard::figure_lab
