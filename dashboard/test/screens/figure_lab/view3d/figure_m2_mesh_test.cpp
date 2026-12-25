// Qt-free ctest for M2 mesh stations, perimeter, facing, half-spans and the CPU bench.

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

#include "screens/figure_lab/core/honest.hpp"
#include "screens/figure_lab/view3d/figure_bench.hpp"
#include "screens/figure_lab/view3d/figure_measure.hpp"
#include "screens/figure_lab/view3d/figure_mesh.hpp"
#include "screens/figure_lab/view3d/figure_slice.hpp"
#include "screens/figure_lab/view3d/figure_stations.hpp"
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

bool near(double a, double b, double eps) { return std::abs(a - b) <= eps; }

}  // namespace

int main() {
  const double H = 1.7;
  const FigureMesh man = figure_from_triangles(figlab_test::mannequin(H));

  // A04: stations come from the mesh. Bust depth peak, waist min width, hips max width.
  {
    const MeshStations st = derive_stations(man);
    expect(st.source == "derived", "mannequin stations are derived");
    expect(st.found[0] && st.found[1] && st.found[2], "all three stations found");
    expect(st.band_at[0] > st.band_at[1] && st.band_at[1] > st.band_at[2], "bust > waist > hips");
    expect(st.band_at[1] > 0.54 && st.band_at[1] < 0.70, "waist sits in the waist band");
  }

  // Perimeter of a cylinder is about pi * diameter.
  {
    std::vector<float> tri;
    figlab_test::cylinder(tri, 0, 0, 0.15, 0.15, 0, H);
    const FigureMesh f = figure_from_triangles(tri);
    const FigureSlice s = slice_figure(f, 0.62 * H);
    const double peri = slice_perimeter(s);
    expect(near(peri, 2 * figlab_test::kPi * 0.15, 0.04),
           "cylinder perimeter ~ 2 pi r (got " + std::to_string(peri) + ")");
  }

  // Facing from shoulders and hips.
  {
    std::vector<float> tri;
    figlab_test::cylinder(tri, 0, 0, 0.16, 0.10, 0, H, 64, 24, 20.0 * figlab_test::kPi / 180.0);
    const FigureMesh f = figure_from_triangles(tri);
    const auto facing = figure_facing_shoulders_hips(f);
    expect(facing && near(std::abs(*facing), 20.0, 4.0), "turned figure facing from slice axes");
  }

  // Unplaced readings use derived stations; truncated stays unreliable.
  {
    const CardTargets card{"testa", 170.0, "tall", "athletic", "large"};
    const FigureReadings r =
        measure_figure(man, man, FigureProfile{}, card, {false, false, false});
    expect(r.original[1].station_source == "derived", "unplaced waist is derived from the mesh");
    expect(r.original[1].perimeter_units > 0, "waist perimeter is reported");
    expect(r.original[1].half_left > 0 && r.original[1].half_right > 0, "half-spans reported");
    const auto head = measure_head_height(man);
    expect(head && *head > 0.05 * H && *head < 0.30 * H, "mannequin head height is measured from the neck");
    FigureMesh cut = man;
    cut.truncated = true;
    const FigureReadings rc =
        measure_figure(cut, cut, FigureProfile{}, card, {true, true, true});
    expect(rc.original[0].m.confidence == Confidence::Unreliable, "truncated mesh is unreliable");
  }

  // A17 bench: CPU silhouettes against slice truth.
  {
    const BenchReport bench = run_measure_bench(man);
    expect(!bench.rows.empty(), "bench writes rows");
    expect(bench_table(bench).find("waist_width") != std::string::npos, "bench table names waist");
    // Front silhouette of a clean mannequin should be in the same order of magnitude as truth.
    for (const BenchRow& row : bench.rows) {
      if (row.condition == "front" && row.measurement == "waist_width") {
        expect(row.truth > 0 && row.measured > 0, "front waist has truth and a 2D measure");
      }
    }
  }

  if (g_failures) {
    std::cerr << g_failures << " failure(s)\n";
    return 1;
  }
  return 0;
}
