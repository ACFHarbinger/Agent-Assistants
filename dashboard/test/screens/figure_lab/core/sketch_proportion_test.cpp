// Qt-free ctest for SketchProportionModel (HITL-DASH Figure Lab).

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

#include "screens/figure_lab/core/sketch_proportion.hpp"

using namespace rp::dashboard::figure_lab;

namespace {

void expect(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    std::exit(1);
  }
}

bool near(double a, double b, double eps = 1e-6) { return std::abs(a - b) <= eps; }

const ProportionDeltaRow* find_row(const SketchProportionReport& r, const std::string& key) {
  for (const ProportionDeltaRow& row : r.rows) {
    if (row.key == key) return &row;
  }
  return nullptr;
}

}  // namespace

int main() {
  // 1. All 10 landmarks start unplaced; no stature or ratio is invented.
  {
    SketchProportionModel model;
    CardTargets card{"aurora", 155.0, "short", "athletic", "huge"};
    expect(model.placed_count() == 0, "starts with 0 landmarks");
    expect(model.next_unplaced() == SketchLandmark::Crown, "first unplaced is Crown");
    const SketchProportionReport empty = model.evaluate(card, 7.5);
    expect(!empty.has_stature, "no stature without Crown and Heel");
    expect(!empty.measured_head_units.has_value(), "no head units without landmarks");
    const auto* head_row = find_row(empty, "head_height");
    expect(head_row && !head_row->measured.has_value() && !head_row->delta.has_value(),
           "empty sketch leaves measured and delta unset");
  }

  // 2. Placing all 10 landmarks computes exact ratios and signed %H deltas vs card targets.
  {
    SketchProportionModel model;
    CardTargets card{"testa", 170.0, "average", "athletic", "medium"};
    // Total stature = 1000 px (Crown y=100, Heel y=1100)
    model.place_landmark(SketchLandmark::Crown, 400.0, 100.0);
    model.place_landmark(SketchLandmark::Chin, 400.0, 250.0);  // 150 px -> 15.0 %H (vs 13.33 %H)
    model.place_landmark(SketchLandmark::LeftShoulder, 290.0, 280.0);
    model.place_landmark(SketchLandmark::RightShoulder, 510.0, 280.0);  // width 220 px -> 22.0 %H (vs 23.5 %H)
    model.place_band_with_span(SketchLandmark::Bust, 400.0, 390.0, 305.0, 495.0);   // 71.0 %H, w=19.0 %H
    model.place_band_with_span(SketchLandmark::Waist, 400.0, 480.0, 320.0, 480.0);  // 62.0 %H, w=16.0 %H
    model.place_band_with_span(SketchLandmark::Hip, 400.0, 580.0, 300.0, 500.0);    // 52.0 %H, w=20.0 %H
    model.place_landmark(SketchLandmark::Crotch, 400.0, 620.0);                     // 48.0 %H
    model.place_landmark(SketchLandmark::Knee, 400.0, 840.0);                       // 26.0 %H
    model.place_landmark(SketchLandmark::Heel, 400.0, 1100.0);

    expect(model.placed_count() == 10, "all 10 landmarks placed");
    expect(!model.next_unplaced().has_value(), "no unplaced landmark left");

    const SketchProportionReport r = model.evaluate(card, 7.5);
    expect(r.has_stature && near(r.stature_px, 1000.0), "stature is 1000 px");
    expect(r.cm_per_px && near(*r.cm_per_px, 0.17), "170 cm / 1000 px = 0.17 cm/px");
    expect(r.measured_head_units && near(*r.measured_head_units, 1000.0 / 150.0),
           "head units = stature / head");
    expect(r.target_head_units && near(*r.target_head_units, 7.5), "target head units = 7.5");

    const auto* head_row = find_row(r, "head_height");
    expect(head_row && head_row->measured && near(*head_row->measured, 15.0), "head = 15.0 %H");
    expect(head_row->target && near(*head_row->target, 100.0 / 7.5), "target head = 13.33 %H");
    expect(head_row->delta && near(*head_row->delta, 15.0 - 100.0 / 7.5),
           "signed head %H delta matches measured - target");
    expect(*head_row->delta > 0.0 && format_signed_pct_h(*head_row->delta) == "+1.7 %H",
           "positive signed %H formatting");

    const auto* sw_row = find_row(r, "shoulder_width");
    expect(sw_row && sw_row->measured && near(*sw_row->measured, 22.0), "shoulder width = 22.0 %H");
    expect(sw_row->target && near(*sw_row->target, 23.5), "athletic shoulder target = 23.5 %H");
    expect(sw_row->delta && near(*sw_row->delta, -1.5), "signed shoulder delta = -1.5 %H");
    expect(format_signed_pct_h(*sw_row->delta) == "-1.5 %H", "negative signed %H formatting");

    const auto* bust_h = find_row(r, "bust_height");
    expect(bust_h && bust_h->measured && near(*bust_h->measured, 71.0) &&
               bust_h->delta && near(*bust_h->delta, -1.0),
           "bust height 71.0 vs 72.0 -> -1.0 %H");

    const auto* waist_w = find_row(r, "waist_width");
    expect(waist_w && waist_w->measured && near(*waist_w->measured, 16.0) &&
               waist_w->delta && near(*waist_w->delta, 1.0),
           "waist width 16.0 vs 15.0 -> +1.0 %H");

    const auto* wh_ratio = find_row(r, "waist_to_hip");
    expect(wh_ratio && wh_ratio->measured && near(*wh_ratio->measured, 160.0 / 200.0),
           "waist:hip ratio = 0.80");

    // Coordinates stay exactly where placed (zero auto-correction).
    expect(near(model.mark(SketchLandmark::Crown).x, 400.0) &&
               near(model.mark(SketchLandmark::Crown).y, 100.0),
           "Crown stays exact");
    expect(near(model.mark(SketchLandmark::Waist).y, 480.0), "Waist stays exact");
  }

  // 3. Explicit card head_heights overrides height_class, and non-human omits human targets.
  {
    CardTargets aurora{"aurora", 155.0, "short", "athletic", "huge"};
    const CardProportionTargets at = card_proportion_targets(aurora, 7.5);
    expect(at.head_heights && near(*at.head_heights, 7.5),
           "explicit head_heights 7.5 overrides height_class=short");

    CardTargets nh{"slime", std::nullopt, "non-human", "non-human", "n/a"};
    const CardProportionTargets nht = card_proportion_targets(nh);
    expect(!nht.head_heights.has_value() && !nht.shoulder_width_pct.has_value() &&
               !nht.bust_width_pct.has_value(),
           "non-human card produces no invented human targets");
  }

  // 4. Undo and clear behave cleanly and reversibly.
  {
    SketchProportionModel model;
    model.place_landmark(SketchLandmark::Crown, 100.0, 50.0);
    model.place_landmark(SketchLandmark::Heel, 100.0, 850.0);
    model.place_landmark(SketchLandmark::Waist, 105.0, 350.0);
    expect(model.placed_count() == 3 && model.can_undo(), "3 marks before undo");
    expect(model.undo(), "undo succeeds");
    expect(model.placed_count() == 2 && !model.mark(SketchLandmark::Waist).placed,
           "undo removed Waist");
    model.clear_all();
    expect(model.placed_count() == 0, "clear_all removes all landmarks");
    expect(model.undo() && model.placed_count() == 2, "undo restores pre-clear marks");
    model.clear_landmark(SketchLandmark::Crown);
    expect(model.placed_count() == 1 && !model.mark(SketchLandmark::Crown).placed,
           "clear_landmark removes only Crown");
  }

  std::cout << "sketch_proportion_test: ok\n";
  return 0;
}
