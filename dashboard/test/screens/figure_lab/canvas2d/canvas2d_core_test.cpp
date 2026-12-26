// Qt-free ctest for the Figure Lab 2D canvas core (VIZ-STUDIO): the row warp, handle ->
// measurement maths, confidence rules, the frozen ruler and the pixel budget. Synthetic
// fixtures only ("testa").

#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#include "screens/figure_lab/canvas2d/canvas2d_model.hpp"
#include "screens/figure_lab/canvas2d/art_comparison.hpp"
#include "screens/figure_lab/canvas2d/canvas2d_warp.hpp"

using namespace rp::dashboard::figure_lab;

namespace {

int g_checks = 0;
int g_failures = 0;

void expect(bool cond, const std::string& msg) {
  ++g_checks;
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    ++g_failures;
  }
}

bool near(double a, double b, double eps = 1e-9) { return std::abs(a - b) <= eps; }

bool has_reason(const BandReading& r, const std::string& needle) {
  for (const auto& s : r.measurement.reasons) {
    if (s.find(needle) != std::string::npos) return true;
  }
  return false;
}

CardTargets testa_targets() {
  CardTargets t;
  t.id = "testa";
  t.height_cm = 170.0;
  t.height_class = "average";
  t.build = "athletic";
  t.bust_grade = "medium";
  return t;
}

// A frame 1000 px tall: crown at 100, floor at 1100, centre 400; all placed.
CanvasLandmarks placed_landmarks() {
  CanvasLandmarks lm = default_landmarks(800, 1200);
  lm.frame = ImageFrame{400, 1100, 100};
  for (const char* n : {"crown", "floor", "centre", "bust", "waist", "hips"}) lm.mark_placed(n);
  return lm;
}

BandEdges edges_all(double half_bust, double half_waist, double half_hips, double cx = 400) {
  BandEdges e;
  e[0].left = cx - half_bust;
  e[0].right = cx + half_bust;
  e[1].left = cx - half_waist;
  e[1].right = cx + half_waist;
  e[2].left = cx - half_hips;
  e[2].right = cx + half_hips;
  return e;
}

void test_art_comparison() {
  CanvasLandmarks lm;
  lm.frame = {160, 900, 100};
  CardTargets card;
  card.height_cm = 180.;
  ArtGuides guides;
  expect(!guides.headUnits(lm), "unplaced chin never supplies a head unit");
  expect(!compare_height(lm, card, 1.05, .03), "an unplaced frame is uncalibrated");
  lm.mark_placed(kPlacedCrown);
  lm.mark_placed(kPlacedFloor);
  expect(guides.place(Guide::Chin, 200, lm.frame), "place chin");
  expect(!guides.place(Guide::Eyes, 204, lm.frame), "eyes cannot cross placed chin");
  expect(guides.place(Guide::Eyes, 155, lm.frame), "place eyes");
  expect(guides.place(Guide::Knees, 690, lm.frame), "place knees");
  expect(!guides.place(Guide::Knees, 910, lm.frame), "knees cannot cross the floor");
  expect(near(guides.headUnits(lm).value_or(0), 8), "height divided by crown-to-chin");
  auto comparison = compare_height(lm, card, 1.03, .03);
  expect(comparison && comparison->within && near(comparison->difference_cm, 5.4),
         "inclusive tolerance at the frozen scale");
  comparison = compare_height(lm, card, .96, .03);
  expect(comparison && !comparison->within && near(comparison->difference_cm, -7.2),
         "signed difference outside corridor");
  expect(!compare_height(lm, {}, 1., .03), "no fabricated target");
  const auto a = lineup_placement(lm.frame, 180, 3, 250, 600);
  const ImageFrame other{70, 450, 50};
  const auto b = lineup_placement(other, 150, 3, 550, 600);
  expect(a && b && near(a->top + 900 * a->scale, 600) && near(b->top + 450 * b->scale, 600),
         "both feet on one common floor");
  expect(a && b && near(a->top + 100 * a->scale, 60) && near(b->top + 50 * b->scale, 150),
         "real height ratio independent of image size");
  const auto overlay = align_frame(other, lm.frame);
  expect(overlay && near(overlay->scale, 2.) && near(overlay->left + 70 * 2, 160) &&
         near(overlay->top + 450 * 2, 900), "overlay centre and floor aligned");
  expect(!align_frame({}, lm.frame) && !lineup_placement(other, 0, 1, 0, 0),
         "invalid frame or height never scaled");
  lm.frame.crown_y = 210;
  expect(!guides.headUnits(lm), "invalidated chin does not give a gauge");
}

void test_landmarks() {
  CanvasLandmarks lm = default_landmarks(500, 1000);
  expect(near(lm.frame.centre_x, 250) && near(lm.frame.crown_y, 40) && near(lm.frame.floor_y, 960),
         "default frame from image size");
  expect(lm.placed.empty(), "nothing placed by default");
  lm.mark_placed("waist");
  lm.mark_placed("waist");
  expect(lm.placed.size() == 1 && lm.band_placed(Band::Waist), "mark_placed has no duplicates");

  const ImageFrame f{400, 1100, 100};
  expect(near(band_row(f, 0.62), 1100 - 620), "band row from fraction");
  expect(near(band_fraction_at_row(f, 480), 0.62), "fraction from row");

  CanvasLandmarks p = placed_landmarks();
  set_band_row(p, Band::Waist, band_row(p.frame, 0.60));
  expect(near(p.bands[1], 0.60), "dragging the waist line sets its fraction");
  set_band_row(p, Band::Hips, band_row(p.frame, 0.90));  // dragged above the waist
  expect(p.bands[0] > p.bands[1] && p.bands[1] > p.bands[2], "band order kept after a drag");

  // effective_profile takes placed bands only.
  CanvasLandmarks q = default_landmarks(800, 1200);
  q.bands = {0.75, 0.58, 0.49};
  q.mark_placed("waist");
  const FigureProfile eff = effective_profile(FigureProfile{}, q);
  expect(near(eff.band_at[1], 0.58), "placed waist goes into the profile");
  expect(near(eff.band_at[0], 0.72) && near(eff.band_at[2], 0.52), "unplaced bands keep defaults");
}

void test_ruler() {
  const CardTargets t = testa_targets();
  CanvasLandmarks lm = placed_landmarks();
  RulerScale r = ruler_scale(lm, t);
  expect(r.basis == ScaleBasis::CardHeight && r.cm_per_px && near(*r.cm_per_px, 0.17),
         "card height over crown-floor gives cm per px");

  CanvasLandmarks unplaced = default_landmarks(800, 1200);
  r = ruler_scale(unplaced, t);
  expect(r.basis == ScaleBasis::None && !r.cm_per_px, "no scale from a default frame (F7)");
  expect(r.reason.find("crown and floor") != std::string::npos, "reason names crown and floor");

  CardTargets no_height = t;
  no_height.height_cm.reset();
  r = ruler_scale(lm, no_height);
  expect(r.basis == ScaleBasis::None && r.reason.find("height_cm") != std::string::npos,
         "no card height, no scale");

  CanvasLandmarks upside = lm;
  upside.frame.floor_y = 50;
  r = ruler_scale(upside, t);
  expect(r.basis == ScaleBasis::None, "floor above crown, no scale");
}

void test_frozen_ruler() {
  const CardTargets t = testa_targets();
  CanvasLandmarks lm = placed_landmarks();
  FrozenRuler fr;
  const RulerScale before = ruler_scale(lm, t);
  expect(!fr.frozen() && near(*fr.effective(before).cm_per_px, 0.17), "thawed ruler follows live");
  fr.begin(before);
  lm.frame.crown_y = 300;  // the frame changes during the edit
  const RulerScale live = ruler_scale(lm, t);
  expect(!near(*live.cm_per_px, 0.17), "live ruler moved");
  expect(fr.frozen() && near(*fr.effective(live).cm_per_px, 0.17), "frozen ruler keeps cm/px");
  fr.begin(live);  // a second begin keeps the first value
  expect(near(*fr.effective(live).cm_per_px, 0.17), "nested begin keeps the first ruler");
  fr.end();
  expect(!fr.frozen() && near(*fr.effective(live).cm_per_px, *live.cm_per_px),
         "after the edit the ruler follows live again");

  // A height_scale edit never refits the ruler: the preview reading of a band is the original
  // px times the band factor on the same cm/px.
  CanvasLandmarks lm2 = placed_landmarks();
  const RulerScale ruler = ruler_scale(lm2, t);
  const auto before_r = read_bands(lm2, edges_all(100, 80, 110), t, ruler, false);
  FigureProfile p;
  p.height_scale = 1.10;
  const auto after_r = preview_bands(before_r, effective_profile(p, lm2), false);
  expect(near(*reading_cm(after_r[1]), *reading_cm(before_r[1])),
         "height_scale alone does not change a width in cm");
}

void test_readings() {
  const CardTargets t = testa_targets();
  const CanvasLandmarks lm = placed_landmarks();
  const RulerScale ruler = ruler_scale(lm, t);

  // Handle distance -> width_units and width_cm.
  const BandEdges edges = edges_all(100, 80, 110);
  const auto r = read_bands(lm, edges, t, ruler, false);
  expect(r[1].has_reading && near(r[1].measurement.width_units, 160), "waist width is handle distance");
  expect(near(*r[1].measurement.width_cm, 160 * 0.17), "waist width in cm");
  expect(r[1].measurement.depth_units == 0 && !r[1].measurement.depth_cm, "front view: no depth");
  expect(r[1].measurement.confidence == Confidence::Good && r[1].measurement.reasons.empty(),
         "placed everything: good");
  expect(r[1].basis == ScaleBasis::CardHeight, "basis recorded");

  // Side view puts the distance in depth.
  const auto s = read_bands(lm, edges, t, ruler, true);
  expect(near(s[2].measurement.depth_units, 220) && s[2].measurement.width_units == 0 &&
             near(*s[2].measurement.depth_cm, 220 * 0.17),
         "side view: handle distance is depth");

  // Swapped handles still measure a positive distance.
  BandEdges swapped = edges;
  std::swap(swapped[0].left, swapped[0].right);
  expect(near(read_band(lm, swapped, Band::Bust, t, ruler, false).measurement.width_units, 200),
         "swapped handles measure the distance");

  // Edges not placed -> no reading, no zero width.
  BandEdges missing = edges;
  missing[1].right.reset();
  const BandReading none = read_band(lm, missing, Band::Waist, t, ruler, false);
  expect(!none.has_reading && none.measurement.width_units == 0 && !none.measurement.width_cm,
         "missing edge: no reading");
  expect(none.status.find("right edge") != std::string::npos, "missing edge named");
  BandEdges empty{};
  expect(read_band(lm, empty, Band::Hips, t, ruler, false).status.find("not placed") !=
             std::string::npos,
         "no handles at all: no reading");

  // Default (unplaced) band line -> low with a reason.
  CanvasLandmarks partly = lm;
  partly.placed = {"crown", "floor", "centre", "waist"};
  const BandReading bust = read_band(partly, edges, Band::Bust, t, ruler, false);
  expect(bust.has_reading && bust.measurement.confidence == Confidence::Low,
         "default band line: low");
  expect(has_reason(bust, "default, not placed"), "default band reason");

  // No scale -> basis none, no cm, low.
  CanvasLandmarks noscale = lm;
  noscale.placed = {"bust", "waist", "hips"};
  const RulerScale none_ruler = ruler_scale(noscale, t);
  const BandReading w = read_band(noscale, edges, Band::Waist, t, none_ruler, false);
  expect(w.basis == ScaleBasis::None && !w.measurement.width_cm && near(w.measurement.width_units, 160),
         "no scale: px only");
  expect(w.measurement.confidence == Confidence::Low && has_reason(w, "no scale"), "no scale: low");

  // Alpha-fit edges are an envelope; several spans on the row say so.
  BandEdges alpha = edges;
  alpha[1].from_alpha = true;
  alpha[1].alpha_spans = 3;
  const BandReading a = read_band(lm, alpha, Band::Waist, t, ruler, false);
  expect(a.measurement.confidence == Confidence::Low && has_reason(a, "envelope") &&
             has_reason(a, "3 solid spans"),
         "alpha fit: low, envelope and span count");

  // Edges on top of each other -> unreliable.
  BandEdges tiny = edges;
  tiny[0].left = 400.0;
  tiny[0].right = 400.4;
  expect(read_band(lm, tiny, Band::Bust, t, ruler, false).measurement.confidence ==
             Confidence::Unreliable,
         "sub-pixel width: unreliable");

  // Targets: the bust grade or "no target"; never a centimetre.
  expect(r[0].target == "medium", "bust target is the card grade");
  expect(r[1].target == "no target" && r[2].target == "no target", "waist/hips: no target");
  CardTargets blank = t;
  blank.bust_grade.clear();
  expect(band_target(blank, Band::Bust) == "no target", "no grade: no target");
  const std::string line = format_reading(r[0], false);
  expect(line.find("target: medium") != std::string::npos && line.find("34.0 cm") != std::string::npos,
         "formatted line: " + line);
  expect(format_reading(none, false).find("no reading") != std::string::npos, "formatted no reading");

  // Ratios.
  const auto wh = band_ratio(r, Band::Waist, Band::Hips);
  expect(wh && near(*wh, 160.0 / 220.0), "waist:hips ratio");
  const auto none_ratio = read_bands(lm, missing, t, ruler, false);
  expect(!band_ratio(none_ratio, Band::Waist, Band::Hips), "ratio needs both readings");

  // Preview readings follow the band factor.
  FigureProfile p;
  p.band(Band::Waist).width = 0.9;
  p.band(Band::Hips).depth = 1.2;
  const FigureProfile eff = effective_profile(p, lm);
  const auto after = preview_bands(r, eff, false);
  expect(near(after[1].measurement.width_units, 160 * 0.9, 1e-9) &&
             near(*after[1].measurement.width_cm, 160 * 0.17 * 0.9, 1e-9),
         "preview waist = before x width factor");
  expect(near(after[2].measurement.width_units, 220), "hip depth factor leaves front width");
  const auto after_side = preview_bands(s, eff, true);
  expect(near(after_side[2].measurement.depth_units, 220 * 1.2, 1e-9), "side preview uses depth");
}

void test_pixel_budget() {
  expect(near(*mm_per_screen_px(0.17, 1.0), 1.7), "1 px = 1.7 mm at 1x");
  expect(near(*mm_per_screen_px(0.17, 2.0), 0.85), "zoom halves the budget");
  expect(!mm_per_screen_px(std::nullopt, 1.0), "no scale: no budget");
  RulerScale r;
  r.cm_per_px = 0.17;
  r.basis = ScaleBasis::CardHeight;
  const std::string text = pixel_budget_text(r, 2.0);
  expect(text.find("1 px = 0.85 mm") != std::string::npos && text.find("card_height") != std::string::npos,
         "budget text: " + text);
  RulerScale none;
  none.reason = "no scale: crown line not placed";
  expect(pixel_budget_text(none, 1.0).find("? mm") != std::string::npos, "budget text without scale");
}

void test_row_warp() {
  FigureProfile p;
  p.height_scale = 1.04;
  p.band(Band::Bust).width = 1.12;
  p.band(Band::Bust).depth = 0.9;
  p.band(Band::Waist).width = 0.92;
  p.band(Band::Hips).width = 1.07;
  p.band(Band::Hips).depth = 1.15;
  const ImageFrame frame{320, 1500, 90};
  for (bool side : {false, true}) {
    for (double y = 0; y < 1600; y += 13.5) {
      const RowWarp rw = warp_row(p, frame, y, side);
      for (double x : {0.0, 150.0, 320.0, 401.5, 639.0}) {
        const Point2 ref = unapply_image(p, frame, {x, y}, side);
        const double sx = frame.centre_x + (x - frame.centre_x) * rw.inv_k;
        expect(near(sx, ref.x, 1e-9) && near(rw.src_y, ref.y, 1e-9),
               std::string("row warp agrees with unapply_image (") + (side ? "side" : "front") + ")");
      }
    }
  }
  // Identity: every row maps to itself with factor 1.
  const RowWarp id = warp_row(FigureProfile{}, frame, 700, false);
  expect(near(id.src_y, 700) && near(id.inv_k, 1.0), "identity row warp");
}

std::vector<std::uint32_t> make_figure(int w, int h, int cx, int half_w) {
  // Transparent background with an opaque red bar of half-width half_w about cx, plus two
  // "arms" at row 50 to give several spans there.
  std::vector<std::uint32_t> px(static_cast<std::size_t>(w * h), 0u);
  for (int y = 0; y < h; ++y) {
    for (int x = cx - half_w; x < cx + half_w; ++x) px[static_cast<std::size_t>(y * w + x)] = 0xFFFF0000u;
  }
  for (int x : {2, 3, 4, w - 5, w - 4}) px[static_cast<std::size_t>(50 * w + x)] = 0xFF00FF00u;
  return px;
}

void test_pixels() {
  const int w = 64, h = 100;
  std::vector<std::uint32_t> src = make_figure(w, h, 32, 10);
  const PixelBuffer in{src.data(), w, h, w};
  expect(has_transparency(in), "figure has transparency");
  std::vector<std::uint32_t> opaque(16, 0xFF000000u);
  expect(!has_transparency(PixelBuffer{opaque.data(), 4, 4, 4}), "opaque buffer");

  // Alpha fit: the run under the centre, and the span count.
  AlphaRowFit fit = fit_edges_from_alpha(in, 20, 32.0);
  expect(fit.left && fit.right && near(*fit.left, 22) && near(*fit.right, 42) && fit.spans == 1,
         "alpha fit finds the body run");
  fit = fit_edges_from_alpha(in, 50, 32.0);
  expect(fit.spans == 3 && near(*fit.left, 22), "alpha fit counts the arm spans");
  fit = fit_edges_from_alpha(in, 20, 5.0);
  expect(!fit.left && fit.spans == 1, "transparent centre: no fit");
  expect(!fit_edges_from_alpha(in, -1, 32).left, "row out of range: no fit");

  // Identity warp copies the image (nearest and bilinear).
  std::vector<std::uint32_t> out(src.size(), 0xDEADBEEFu);
  const MutablePixelBuffer dst{out.data(), w, h, w};
  const ImageFrame frame{32, 95, 5};
  warp_pixels(in, dst, FigureProfile{}, frame, false, Sampling::Nearest);
  expect(out == src, "identity warp (nearest) copies the image");
  warp_pixels(in, dst, FigureProfile{}, frame, false, Sampling::Bilinear);
  expect(out == src, "identity warp (bilinear) copies the image");

  // A wider waist widens the opaque run at the waist row of the output, and not at the feet.
  FigureProfile p;
  p.band(Band::Waist).width = 1.5;
  warp_pixels(in, dst, p, frame, false, Sampling::Nearest);
  const PixelBuffer warped{out.data(), w, h, w};
  const int waist_row = static_cast<int>(band_row(frame, p.band_at[1]));
  const AlphaRowFit at_waist = fit_edges_from_alpha(warped, waist_row, 32.0);
  expect(at_waist.left && near(*at_waist.right - *at_waist.left, 30, 1.0),
         "waist run is 1.5x wider after the warp");
  const AlphaRowFit at_feet = fit_edges_from_alpha(warped, 94, 32.0);
  expect(at_feet.left && near(*at_feet.right - *at_feet.left, 20), "feet unchanged");

  // The side view ignores width factors.
  warp_pixels(in, dst, p, frame, true, Sampling::Nearest);
  expect(out == src, "side warp ignores the width factor");

  // A half-size preview.
  std::vector<std::uint32_t> small(static_cast<std::size_t>((w / 2) * (h / 2)), 0u);
  warp_pixels(in, MutablePixelBuffer{small.data(), w / 2, h / 2, w / 2}, p, frame, false,
              Sampling::Bilinear);
  const AlphaRowFit small_fit =
      fit_edges_from_alpha(PixelBuffer{small.data(), w / 2, h / 2, w / 2}, waist_row / 2, 16.0);
  expect(small_fit.left && near(*small_fit.right - *small_fit.left, 15, 1.5),
         "half-size preview keeps the proportion");

  // Taller figure: the crown row moves up.
  FigureProfile tall;
  tall.height_scale = 0.5;
  warp_pixels(in, dst, tall, frame, false, Sampling::Nearest);
  expect(out[static_cast<std::size_t>(20 * w + 32)] == 0u &&
             out[static_cast<std::size_t>(90 * w + 32)] == 0xFFFF0000u,
         "height_scale 0.5 leaves the top rows empty and the feet in place");
}

// A width factor of 0 gives inv_k = 1e6. On an image over ~2150 px wide, a source x far from
// the centre is beyond the int range; the samplers must reject it as a double, not cast it.
void test_degenerate_warp() {
  const int w = 4400, h = 8;
  std::vector<std::uint32_t> src(static_cast<std::size_t>(w * h), 0xFF00FF00u);
  const PixelBuffer in{src.data(), w, h, w};
  std::vector<std::uint32_t> out(src.size(), 0xDEADBEEFu);
  const MutablePixelBuffer dst{out.data(), w, h, w};
  const ImageFrame frame{2200.5, 8, 0};
  FigureProfile p;
  p.falloff = 10.0;  // every row sits inside all three bumps, so the factor is 0 throughout
  for (Band b : kBands) p.band(b).width = 0.0;
  for (Sampling s : {Sampling::Nearest, Sampling::Bilinear}) {
    warp_pixels(in, dst, p, frame, false, s);
    expect(out[4] == 0u && out[static_cast<std::size_t>(w - 4)] == 0u,
           "zero width factor: far columns are transparent");
    expect(out[2200] == 0xFF00FF00u, "zero width factor: the centre column keeps its pixel");
  }
}

// Crown and floor drags when a stored frame lies outside [-h, 2h]: the bounds cross, and the
// frame must stay valid (crown above floor by the minimum).
void test_frame_drag_bounds() {
  const double h = 100, gap = 4;
  expect(near(dragged_crown_row(-500, 90, h, gap), -100), "crown stops at -h");
  expect(near(dragged_crown_row(95, 90, h, gap), 86), "crown stays above the floor");
  expect(near(dragged_crown_row(50, -1000, h, gap), -1004), "crossed bounds: crown above floor");
  expect(near(dragged_floor_row(1000, 10, h, gap), 200), "floor stops at 2h");
  expect(near(dragged_floor_row(5, 10, h, gap), 14), "floor stays below the crown");
  expect(near(dragged_floor_row(50, 500, h, gap), 504), "crossed bounds: floor below crown");
}

}  // namespace

int main() {
  test_art_comparison();
  test_landmarks();
  test_ruler();
  test_frozen_ruler();
  test_readings();
  test_pixel_budget();
  test_row_warp();
  test_pixels();
  test_degenerate_warp();
  test_frame_drag_bounds();
  std::cout << "canvas2d_core_test: " << (g_checks - g_failures) << "/" << g_checks
            << " checks passed\n";
  return g_failures == 0 ? 0 : 1;
}
