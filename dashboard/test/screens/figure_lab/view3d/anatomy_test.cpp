#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <map>
#include <string>

#include "screens/figure_lab/view3d/anatomy.hpp"
#include "synthetic_figure.hpp"

using namespace rp::dashboard::figure_lab;
using S = Station;
namespace {
int failures = 0;
#define CHECK(test) do { if (!(test)) { std::cerr << __LINE__ << " failed " #test "\n"; ++failures; } } while (false)
void near(double a, double b) { CHECK(std::abs(a - b) < 0.5); }

void samples() {
  using namespace figlab_test;
  auto mesh = figure_from_triangles(mannequin());
  CardTargets card;
  card.height_cm = 170;
  AnatomyMarks marks;
  CHECK(!measure_anatomy(mesh, {}, marks).mm_per_unit);
  CHECK(!measure_anatomy(mesh, card, marks).at(S::Crown).mm);
  marks.confirmed = true;
  auto a = measure_anatomy(mesh, card, marks);
  CHECK(a.basis == ScaleBasis::ModelMetres && a.at(S::Crown).placed);
  CHECK(!a.at(S::Eyes).mm && !a.at(S::Chin).mm && !a.at(S::Inseam).mm);
  near(a.at(S::Crown).mm.value_or(-1), 1700);
  near(a.at(S::Floor).mm.value_or(-1), 0);
  near(dimension(a.at(S::Shoulder), Dimension::Width).value_or(0), 370);
  near(dimension(a.at(S::Bust), Dimension::Width).value_or(0), 320);
  near(dimension(a.at(S::Bust), Dimension::Depth).value_or(0), 240);
  near(dimension(a.at(S::Waist), Dimension::Width).value_or(0), 260);
  near(dimension(a.at(S::Hips), Dimension::Width).value_or(0), 340);
  CHECK(a.at(S::Underbust).section && a.at(S::Underbust).section->isolated);
  CHECK(!difference_mm(a.at(S::Eyes), a.at(S::Chin), Dimension::Height));
  for (auto [s, mm] : {std::pair{S::Eyes, 1610}, {S::Chin, 1480}, {S::Inseam, 785},
                       {S::Knee, 440}, {S::Ankle, 87}, {S::Bust, 1237}})
    marks.height[static_cast<int>(s)] = mm;
  auto manual = measure_anatomy(mesh, card, marks);
  for (int i = 0; i < kStations; ++i) {
    if (marks.height[i]) CHECK(manual.readings[i].placed && manual.readings[i].mm == marks.height[i]);
  }
  marks.height[static_cast<int>(S::Knee)] = 80;
  CHECK(!measure_anatomy(mesh, card, marks).at(S::Knee).mm);

  marks.height = {};
  marks.headwear = 63;
  marks.heel = 24;
  auto masked = measure_anatomy(mesh, card, marks);
  CHECK(difference_mm(masked.at(S::Crown), a.at(S::Crown), Dimension::Height) == -87);
  near(masked.stature, 1613);
  near(masked.mm_per_unit, 1000);
  auto unit = figure_from_triangles(mannequin(1.0));
  const auto scaled = measure_anatomy(unit, card, marks);
  CHECK(scaled.basis == ScaleBasis::CardHeight);
  near(scaled.stature, 1700);
  near(scaled.mm_per_unit, 1787);
  marks.file_metres = true;
  near(measure_anatomy(mesh, {}, marks).stature, 1613);
  marks.heel = 1701;
  CHECK(!measure_anatomy(mesh, card, marks).mm_per_unit);
  mesh.truncated = true;
  const auto bad = measure_anatomy(mesh, card, {});
  CHECK(!bad.mm_per_unit && bad.warning.find("Truncated") != std::string::npos);

  std::vector<float> cylinder_mesh;
  cylinder(cylinder_mesh, 0, 0, 0.1574, 0.1574, 0, 1.7, 256, 2);
  mesh = figure_from_triangles(cylinder_mesh);
  std::string why;
  const auto ring = central_contour(intersect_plane(mesh, 0.872), 1000, why);
  CHECK(ring);
  if (ring) {
    near(ring->width, 314.8);
    near(ring->depth, 314.8);
    near(ring->circumference, 314.8 * kPi);
  }
  auto cut = intersect_plane(mesh, 0.812);
  // An unrelated open prop cannot invalidate an otherwise complete torso.
  cut.segments.push_back({0.3, 0.1, 0.32, 0.2});
  CHECK(central_contour(cut, 1000, why).has_value());
  cut.segments.pop_back();
  cut.segments.pop_back();
  CHECK(!central_contour(cut, 1000, why) && why.find("Open") != std::string::npos);
  cylinder(cylinder_mesh, 0.17, 0, 0.06, 0.055, 0.5, 1.3);
  mesh = figure_from_triangles(cylinder_mesh);
  CHECK(!central_contour(intersect_plane(mesh, 0.86), 1000, why));
  CHECK(why.find("collision") != std::string::npos);
  FigureSlice fused;
  fused.segments = {{-2,-1,2,-1}, {2,-1,2,1}, {2,1,1,1}, {1,1,1,0},
                    {1,0,0,0}, {0,0,0,1}, {0,1,-2,1}, {-2,1,-2,-1}};
  CHECK(!central_contour(fused, 100, why) && why.find("arm") != std::string::npos);
  StationReading before, after;
  after.mm = 201.55;
  before.mm = 200.45;
  CHECK(difference_mm(after, before, Dimension::Height) == 1);
}

// Optional full-cast exercise for development. The synthetic card is a
// calibration fixture only. Report cut availability, never character heights.
void survey(bool full) {
  namespace fs = std::filesystem;
  const fs::path root = fs::path(FIGLAB_REPO_ROOT) / "game/art/models/characters";
  if (!fs::is_directory(root)) return;
  int loaded = 0, valid = 0, withheld = 0, skipped = 0;
  std::map<std::string, int> diagnostics;
  for (const auto& entry : fs::recursive_directory_iterator(root)) {
    if (entry.path().extension() != ".glb") continue;
    FigureMesh mesh;
    std::string error;
    if (!load_figure_glb(entry.path(), mesh, &error, kStudyTriangleLimit)) {
      ++diagnostics[error];
      ++skipped;
      continue;
    }
    CardTargets card;
    card.height_cm = 170;
    const auto report = measure_anatomy(mesh, card, {});
    ++loaded;
    for (S s : {S::Shoulder, S::Bust, S::Underbust, S::Waist, S::Hips}) {
      const auto& row = report.at(s);
      if (row.section) {
        ++valid;
        CHECK(row.section->width > 0 && row.section->depth > 0 &&
              row.section->circumference > 2 * row.section->width);
      } else {
        ++withheld;
        ++diagnostics[row.note.empty() ? report.warning : row.note];
        CHECK(!row.note.empty() || !report.warning.empty());
      }
    }
    if (!full && loaded >= 2) break;
  }
  std::cout << loaded << " real GLBs, " << valid << " closed sections, " << withheld
            << " withheld, " << skipped << " unreadable\n";
  if (loaded) CHECK(valid > 0);
  for (const auto& [message, count] : diagnostics) std::cout << count << " " << message << "\n";
}
}  // namespace

int main(int argc, char** argv) {
  samples();
  survey(argc > 1 && std::string(argv[1]) == "--survey");
  return failures ? 1 : 0;
}
