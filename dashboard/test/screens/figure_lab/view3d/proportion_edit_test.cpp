#include <cmath>
#include <iostream>
#include <limits>

#include "screens/figure_lab/view3d/proportion_edit.hpp"
#include "synthetic_figure.hpp"

using namespace rp::dashboard::figure_lab;
namespace {
int failures = 0;
#define CHECK(test) do { if (!(test)) { std::cerr << __LINE__ << " failed " #test "\n"; ++failures; } } while (false)
void near(double a, double b) { CHECK(std::abs(a - b) < 0.0001); }
}  // namespace

int main() {
  auto points = figlab_test::mannequin();
  for (size_t i = 0; i < points.size(); i += 3) {
    points[i] += 3;
    points[i + 1] -= 2;
    points[i + 2] += 1;
  }
  const auto original = figure_from_triangles(points);
  const auto cached = original.positions;
  AnatomyMarks marks;
  marks.confirmed = true;
  marks.file_metres = true;
  marks.heel = 30;
  marks.headwear = 70;
  marks.height[int(Station::Bust)] = 1200;
  auto ruler = measure_anatomy(original, {}, marks);
  auto edit = edit_frame(original, ruler, marks);
  CHECK(edit.valid());
  near(edit.span, 1.6);
  near(edit.sole, 0.03);
  near(edit.profile.band_at[0], 0.75);
  const auto same = deform_figure(original, edit);
  CHECK(same.positions == original.positions);
  edit.profile.height_scale = 1.1;
  edit.profile.bands[0] = {1.15, 0.85};
  edit.profile.bands[1] = {0.92, 0.96};
  edit.profile.bands[2] = {1.04, 1.12};
  near(edit.figure_point({0, 0.01, 0}).y, 0.01);
  near(edit.figure_point({0, 1.63, 0}).y, 1.79);
  near(edit.figure_point({0, 1.70, 0}).y, 1.86);
  const auto p = edit.world_point({original.origin.x + 0.1, original.origin.y + 1.23,
                                   original.origin.z - 0.1});
  near(p.x - original.origin.x, 0.115);
  near(p.y - original.origin.y, 1.35);
  near(p.z - original.origin.z, -0.085);
  CHECK(edit.torso_radius > 0.);
  for (const double side : {-0.25, 0.25}) {
    const auto arm = edit.figure_point({side, 1.23, .03});
    near(arm.x, side);
    near(arm.z, .03);
    near(arm.y, 1.35);
  }
  const auto adjusted = deform_figure(original, edit);
  near(adjusted.height, 1.86);
  const auto report = preview_report(adjusted, ruler, edit);
  near(report.stature, 1760);
  near(report.at(Station::Bust).mm.value_or(0), 1320);
  CHECK(report.at(Station::Bust).section.has_value());
  CHECK(original.positions == cached && adjusted.positions != original.positions);
  CHECK(adjusted.tri_material == original.tri_material && adjusted.colours == original.colours);
  CHECK(!edit_frame(original, {}, {}).valid());
  edit.profile.band_at[2] = 0.9;
  CHECK(!edit.valid() && deform_figure(original, edit).empty());
  edit.profile.band_at[2] = 0.51;
  edit.profile.bands[2].width = std::numeric_limits<double>::quiet_NaN();
  CHECK(!edit.valid());
  std::cout << failures << " proportion edit failures\n";
  return failures ? 1 : 0;
}
