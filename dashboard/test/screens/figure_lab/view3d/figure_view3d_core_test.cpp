// Qt-free ctest for the Figure Lab 3D core: mesh placement, slicing, readings, scale basis,
// the 200k truncation flag and the CPU raster. Every mesh is synthetic and built here.

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "screens/figure_lab/view3d/figure_measure.hpp"
#include "screens/figure_lab/view3d/figure_mesh.hpp"
#include "screens/figure_lab/view3d/figure_raster.hpp"
#include "screens/figure_lab/view3d/figure_slice.hpp"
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

using figlab_test::cylinder;
using figlab_test::kPi;
using figlab_test::make_glb;

bool has_reason(const MeshBandReading& r, const std::string& needle) {
  for (const auto& s : r.m.reasons) {
    if (s.find(needle) != std::string::npos) return true;
  }
  return false;
}

const MeshBandReading& band(const MeshBandReadings& r, Band b) { return r[static_cast<std::size_t>(b)]; }

}  // namespace

int main() {
  const double H = 1.7;

  // Placement: the floor goes to y = 0 and the torso's median to x = z = 0.
  {
    std::vector<float> tri;
    cylinder(tri, 0.30, -0.20, 0.15, 0.15, 0.5, 0.5 + H);
    const FigureMesh f = figure_from_triangles(tri);
    expect(near(f.height, H, 1e-5), "height is crown minus floor");
    expect(near(f.min_x, -0.15, 1e-4) && near(f.max_x, 0.15, 1e-4), "x is recentred");
    expect(near(f.min_z, -0.15, 1e-4) && near(f.max_z, 0.15, 1e-4), "z is recentred");
  }

  // A cylinder of known radius: width and depth at a band are its diameter; one span.
  {
    std::vector<float> tri;
    cylinder(tri, 0, 0, 0.15, 0.15, 0, H);
    const FigureMesh f = figure_from_triangles(tri);
    const FigureSlice s = slice_figure(f, 0.62 * H);
    expect(!s.empty(), "the waist cut meets the cylinder");
    expect(near(s.width(), 0.30, 1e-4), "cylinder width = diameter (got " + std::to_string(s.width()) + ")");
    expect(near(s.depth(), 0.30, 1e-4), "cylinder depth = diameter");
    expect(s.has_body() && near(s.body_width(), 0.30, 1e-4), "the body is the cylinder");
    expect(s.spans == 1 && s.beside == 0 && s.behind == 0, "one solid span");
    expect(slice_figure(f, H * 1.2).empty(), "a cut above the crown is empty");
  }

  // An ellipse: width and depth differ, the figure faces front.
  {
    std::vector<float> tri;
    cylinder(tri, 0, 0, 0.16, 0.10, 0, H);
    const FigureMesh f = figure_from_triangles(tri);
    const FigureSlice s = slice_figure(f, 0.52 * H);
    expect(near(s.body_width(), 0.32, 1e-4) && near(s.body_depth(), 0.20, 1e-4), "ellipse width and depth");
    expect(s.facing_deg && std::abs(*s.facing_deg) < 3.0, "an ellipse along x faces front");
  }

  // The same ellipse turned 30 degrees: facing is reported and the reading drops to low.
  {
    std::vector<float> tri;
    cylinder(tri, 0, 0, 0.16, 0.10, 0, H, 64, 24, 30.0 * kPi / 180.0);
    const FigureMesh f = figure_from_triangles(tri);
    const FigureSlice s = slice_figure(f, 0.52 * H);
    expect(s.facing_deg && near(std::abs(*s.facing_deg), 30.0, 3.0),
           "turned ellipse facing ~30 (got " + std::to_string(s.facing_deg.value_or(-1)) + ")");
    const FigureProfile p;
    const ScaleInfo scale = choose_scale(f.height, CardTargets{"testa", 170.0, "", "", ""});
    const MeshBandReadings r = measure_bands(f, p, scale, CardTargets{}, {true, true, true});
    expect(band(r, Band::Hips).m.confidence == Confidence::Low && has_reason(band(r, Band::Hips), "turned"),
           "a turned body is low, with the reason");
  }

  // Two cylinders side by side (a torso and an arm): two spans, the body alone is measured,
  // the reading is low with "arms inside the slice".
  {
    std::vector<float> tri;
    cylinder(tri, 0, 0, 0.13, 0.13, 0, H);
    cylinder(tri, 0.22, 0, 0.04, 0.04, 0.45 * H, 0.80 * H);
    cylinder(tri, -0.22, 0, 0.04, 0.04, 0.45 * H, 0.80 * H);
    const FigureMesh f = figure_from_triangles(tri);
    const FigureSlice s = slice_figure(f, 0.62 * H);
    expect(s.spans == 3, "torso and two arms are three spans (got " + std::to_string(s.spans) + ")");
    expect(s.beside == 2 && s.behind == 0, "two parts beside the body");
    expect(near(s.body_width(), 0.26, 1e-3), "body width is the torso alone");
    expect(near(s.width(), 0.52, 1e-3), "envelope width includes the arms");
    const FigureProfile p;
    const CardTargets card{"probe-b", 170.0, "average", "slim", "medium"};
    const ScaleInfo scale = choose_scale(f.height, card);
    const MeshBandReadings r = measure_bands(f, p, scale, card, {true, true, true});
    const MeshBandReading& waist = band(r, Band::Waist);
    expect(waist.spans == 3, "the waist reading carries the span count");
    expect(waist.m.confidence == Confidence::Low, "arms in the slice: low");
    expect(has_reason(waist, "arms inside the slice"), "reason says arms inside the slice");
    expect(near(waist.envelope_width_units, 0.52, 1e-3), "envelope width kept beside the body width");
    // A single arm-free cut (below the arms) stays good when the landmark was placed.
    const FigureSlice low = slice_figure(f, 0.30 * H);
    expect(low.spans == 1, "below the arms: one span");
  }

  // The two-span case: a torso and one arm beside it.
  {
    std::vector<float> tri;
    cylinder(tri, 0, 0, 0.13, 0.13, 0, H);
    cylinder(tri, 0.22, 0, 0.04, 0.04, 0.45 * H, 0.80 * H);
    const FigureMesh f = figure_from_triangles(tri);
    const FigureSlice s = slice_figure(f, 0.62 * H);
    expect(s.spans == 2 && s.beside == 1, "torso and one arm are two spans (got " + std::to_string(s.spans) + ")");
    const CardTargets card{"probe-b", 170.0, "", "", ""};
    const MeshBandReadings r = measure_bands(f, FigureProfile{}, choose_scale(f.height, card), card, {true, true, true});
    const MeshBandReading& waist = band(r, Band::Waist);
    expect(waist.spans == 2 && waist.m.confidence == Confidence::Low && has_reason(waist, "arms inside the slice"),
           "two spans at the waist: low, arms inside the slice");
    expect(near(waist.m.width_units, 0.26, 1e-3), "two spans: the torso alone is measured");
  }

  // Arms touching the torso join the body part (one span), so the waist reads as wide as the
  // hips; the plausibility rule marks it low and says why. A clean mannequin is not flagged.
  {
    std::vector<float> tri;
    cylinder(tri, 0, 0, 0.170, 0.115, 0.00 * H, 0.57 * H);  // legs + hips as one block
    cylinder(tri, 0, 0, 0.130, 0.095, 0.57 * H, 0.67 * H);  // waist
    cylinder(tri, 0, 0, 0.160, 0.120, 0.67 * H, 1.00 * H);  // bust and up
    cylinder(tri, 0.165, 0, 0.04, 0.045, 0.58 * H, 0.66 * H);  // forearms resting on the waist
    cylinder(tri, -0.165, 0, 0.04, 0.045, 0.58 * H, 0.66 * H);
    const FigureMesh f = figure_from_triangles(tri);
    const CardTargets card{"probe-b", 170.0, "", "", ""};
    const MeshBandReadings r = measure_bands(f, FigureProfile{}, choose_scale(f.height, card), card, {true, true, true});
    const MeshBandReading& waist = band(r, Band::Waist);
    expect(waist.spans == 1, "touching arms: one span (got " + std::to_string(waist.spans) + ")");
    expect(waist.m.width_units >= band(r, Band::Hips).m.width_units, "touching arms widen the waist reading");
    expect(waist.m.confidence == Confidence::Low && has_reason(waist, "joined to the body"),
           "a waist as wide as the hips is low, with the reason");
    const FigureMesh clean = figure_from_triangles(figlab_test::mannequin());
    const MeshBandReadings rc = measure_bands(clean, FigureProfile{}, choose_scale(clean.height, card), card,
                                          {true, true, true});
    expect(!has_reason(band(rc, Band::Waist), "joined to the body"), "a clean waist is not flagged");
  }

  // A coat over a body (nested shells) is one part, not three spans.
  {
    std::vector<float> tri;
    cylinder(tri, 0, 0, 0.13, 0.13, 0, H);
    cylinder(tri, 0, 0, 0.18, 0.16, 0.2 * H, 0.8 * H);
    const FigureMesh f = figure_from_triangles(tri);
    const FigureSlice s = slice_figure(f, 0.52 * H);
    expect(s.spans == 1 && s.parts.size() == 1, "nested shells are one solid part");
    expect(near(s.body_width(), 0.36, 1e-3), "the coat is the outside");
  }

  // A ponytail behind the body: depth is the body alone, reading low.
  {
    std::vector<float> tri;
    cylinder(tri, 0, 0, 0.13, 0.10, 0, H);
    cylinder(tri, 0, -0.18, 0.03, 0.03, 0.5 * H, 0.95 * H);
    const FigureMesh f = figure_from_triangles(tri);
    const FigureSlice s = slice_figure(f, 0.62 * H);
    expect(s.behind == 1 && s.beside == 0 && s.spans == 1, "hair behind: overlaps in x, one span");
    expect(near(s.body_depth(), 0.20, 2e-3), "body depth leaves the hair out (got " + std::to_string(s.body_depth()) + ", envelope " + std::to_string(s.depth()) + ", parts " + std::to_string(s.parts.size()) + ")");
  }

  // Scale basis.
  {
    const CardTargets c170{"testa", 170.0, "", "", ""};
    ScaleInfo s = choose_scale(1.70, c170);
    expect(s.basis == ScaleBasis::ModelMetres && s.cm_per_unit && near(*s.cm_per_unit, 100.0, 1e-9),
           "a 1.70 m model with a 170 cm card is in metres");
    s = choose_scale(1.80, c170);
    expect(s.basis == ScaleBasis::ModelMetres, "+10 cm is within 10 %");
    s = choose_scale(1.0, c170);
    expect(s.basis == ScaleBasis::CardHeight && s.cm_per_unit && near(*s.cm_per_unit, 170.0, 1e-9),
           "a unit-high model is scaled to the card");
    s = choose_scale(1.40, c170);
    expect(s.basis == ScaleBasis::CardHeight, "more than 10 % off: card height, not metres");
    s = choose_scale(1.70, CardTargets{"testa", std::nullopt, "", "", ""});
    expect(s.basis == ScaleBasis::None && !s.cm_per_unit, "no card height: no basis, not even metres");
  }

  // Profile at a band, the frozen ruler and the targets.
  {
    std::vector<float> tri;
    cylinder(tri, 0, 0, 0.15, 0.12, 0, H, 64, 60);
    const FigureMesh f = figure_from_triangles(tri);
    FigureProfile p;
    p.band(Band::Hips).width = 1.10;
    p.height_scale = 1.05;
    const FigureMesh adj = apply_profile(f, p);
    expect(near(adj.height, 1.05 * H, 1e-6), "height_scale stretches the figure");
    const CardTargets card{"testa", 170.0, "tall", "athletic", "large"};
    const FigureReadings r = measure_figure(f, adj, p, card, {false, false, false});
    expect(r.scale.basis == ScaleBasis::ModelMetres, "metres basis from the original");
    const MeshBandReading& hips0 = band(r.original, Band::Hips);
    const MeshBandReading& hips1 = band(r.adjusted, Band::Hips);
    expect(near(hips0.m.width_units, 0.30, 2e-3), "original hips width");
    expect(near(hips1.m.width_units, 0.33, 3e-3),
           "adjusted hips width +10 % (got " + std::to_string(hips1.m.width_units) + ")");
    expect(near(hips1.m.depth_units, hips0.m.depth_units, 2e-3), "a width change leaves depth alone");
    expect(hips1.m.width_cm && near(*hips1.m.width_cm, 33.0, 0.3), "adjusted width in cm with the frozen ruler");
    expect(near(adj.height * *r.scale.cm_per_unit, 1.05 * 170.0, 1e-3),
           "frozen ruler: the stretched figure reads 1.05 x the card height");
    expect(band(r.adjusted, Band::Bust).target == "large", "bust shows the card grade");
    expect(band(r.adjusted, Band::Waist).target == "no target", "waist has no target");
    expect(band(r.adjusted, Band::Hips).target == "no target", "hips has no target");
    expect(hips1.m.confidence == Confidence::Low && has_reason(hips1, "not a placed landmark"),
           "a default band height is low");
    const FigureReadings placed = measure_figure(f, adj, p, card, {true, true, true});
    expect(band(placed.adjusted, Band::Hips).m.confidence == Confidence::Good, "placed, clean cut: good");
    const auto ratio = width_ratio(placed.original, Band::Waist, Band::Hips);
    expect(ratio && near(*ratio, 1.0, 1e-3), "waist:hips of a cylinder is 1");
    const auto mm = mm_per_pixel(placed.scale, 200.0);
    expect(mm && near(*mm, 5.0, 1e-9), "1 px = 5 mm at 200 px per metre");
    const FigureReadings none = measure_figure(f, adj, p, CardTargets{}, {true, true, true});
    expect(!band(none.adjusted, Band::Hips).m.width_cm && has_reason(band(none.adjusted, Band::Hips), "no scale"),
           "no basis: no cm, low, says why");
    expect(!mm_per_pixel(none.scale, 200.0), "no basis: no pixel budget");
  }

  // Truncation: a 204,928-triangle mesh read at the Atlas default of 200000 is cut short and
  // every reading is unreliable; read at 400000 it is whole.
  {
    std::vector<float> tri;
    cylinder(tri, 0, 0, 0.15, 0.15, 0, H, 64, 1600);
    const std::size_t n = tri.size() / 9;
    expect(n > 200000, "the synthetic mesh is over 200k triangles");
    const std::vector<std::uint8_t> glb = make_glb(tri);
    FigureMesh cut, whole;
    std::string err;
    expect(parse_figure_glb(glb, cut, &err, 200000), "the GLB parses at 200k: " + err);
    expect(cut.truncated && cut.triangle_count() == 200000, "read at 200k: truncated");
    const FigureReadings rc = measure_figure(cut, cut, FigureProfile{}, CardTargets{"testa", 170.0, "", "", ""},
                                             {true, true, true});
    for (Band b : kBands) {
      expect(band(rc.original, b).m.confidence == Confidence::Unreliable && has_reason(band(rc.original, b), "cut short"),
             std::string("truncated: ") + band_name(b) + " is unreliable");
    }
    const auto t0 = std::chrono::steady_clock::now();
    expect(parse_figure_glb(glb, whole, &err, 400000), "the GLB parses at 400k: " + err);
    const auto t1 = std::chrono::steady_clock::now();
    expect(!whole.truncated && whole.triangle_count() == static_cast<int>(n), "read at 400k: whole");
    const FigureReadings rw = measure_figure(whole, whole, FigureProfile{}, CardTargets{"testa", 170.0, "", "", ""},
                                             {true, true, true});
    expect(band(rw.original, Band::Bust).m.confidence == Confidence::Good, "whole: bust is good");
    expect(band(rw.original, Band::Hips).m.confidence == Confidence::Good, "whole: hips is good");
    // A straight cylinder has no waist: the plausibility rule says so, and nothing else.
    const MeshBandReading& ww = band(rw.original, Band::Waist);
    expect(ww.m.confidence == Confidence::Low && ww.m.reasons.size() == 1 && has_reason(ww, "joined to the body"),
           "whole: a cylinder's waist is low only for being as wide as the hips");
    expect(near(band(rw.original, Band::Waist).m.width_units, 0.30, 1e-4), "whole: waist width");

    // Raster: the whole mesh, front, no pinholes inside the silhouette; time it.
    FigureProfile p;
    p.band(Band::Hips).width = 1.2;
    const auto t2 = std::chrono::steady_clock::now();
    const FigureMesh adj = apply_profile(whole, p);
    const auto t3 = std::chrono::steady_clock::now();
    const RasterFrame frame = fit_frame(600, 800, whole, 0.0);
    const std::vector<std::uint8_t> ghost = render_silhouette(whole, frame);
    const auto t4 = std::chrono::steady_clock::now();
    const FigureImage img = render_figure(&adj, &ghost, frame, RenderOptions{});
    const auto t5 = std::chrono::steady_clock::now();
    const FigureReadings rr = measure_figure(whole, adj, p, CardTargets{"testa", 170.0, "", "", ""}, {true, true, true});
    const auto t6 = std::chrono::steady_clock::now();
    auto ms = [](auto a, auto b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
    std::cout << "timing (204,928 triangles): parse " << ms(t0, t1) << " ms, apply " << ms(t2, t3)
              << " ms, ghost " << ms(t3, t4) << " ms, render " << ms(t4, t5) << " ms, measure both "
              << ms(t5, t6) << " ms\n";
    expect(ms(t2, t3) + ms(t4, t5) + ms(t5, t6) < 1000.0, "apply + render + measure under a second");
    expect(img.covered > 1000, "the figure covers pixels");
    int pinholes = 0;
    const std::uint32_t bg = RenderOptions{}.background;
    for (int y = 0; y < img.height; ++y) {
      int first = -1, last = -1;
      for (int x = 0; x < img.width; ++x) {
        if (img.argb[static_cast<std::size_t>(y * img.width + x)] != bg) {
          if (first < 0) first = x;
          last = x;
        }
      }
      for (int x = first + 1; first >= 0 && x < last; ++x) {
        if (img.argb[static_cast<std::size_t>(y * img.width + x)] == bg) ++pinholes;
      }
    }
    expect(pinholes == 0, "no pinholes inside the silhouette (got " + std::to_string(pinholes) + ")");
    // The ghost is narrower than the adjusted hips: at the hip row the adjusted figure
    // reaches past the ghost outline.
    const int hip_row = static_cast<int>(std::lround(frame.screen_y(p.band_at[2] * whole.height)));
    int ghost_w = 0, fig_w = 0;
    for (int x = 0; x < img.width; ++x) {
      const std::size_t i = static_cast<std::size_t>(hip_row * img.width + x);
      ghost_w += ghost[i];
      fig_w += img.argb[i] != bg ? 1 : 0;
    }
    expect(fig_w > ghost_w + 4, "adjusted hips are wider than the ghost (" + std::to_string(fig_w) + " vs " +
                                    std::to_string(ghost_w) + " px)");
    expect(near(fig_w, 0.30 * 1.2 * frame.px_per_unit, 3.0), "rendered hip width matches the profile");
    const MeshBandReading& h = band(rr.adjusted, Band::Hips);
    expect(near(h.m.width_units, 0.36, 2e-3), "measured adjusted hips +20 %");
  }

  // Views.
  expect(view_yaw_degrees(FigureView::Side) == 90.0 && view_yaw_degrees(FigureView::ThreeQuarterRight) == -45.0,
         "view yaws");
  expect(std::string(view_name(FigureView::Back)) == "back", "view names");

  if (g_failures) {
    std::cerr << g_failures << " failure(s)\n";
    return 1;
  }
  std::cout << "figure_lab_view3d_core_tests: all passed\n";
  return 0;
}
