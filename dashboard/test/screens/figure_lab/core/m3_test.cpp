// Qt-free ctest for Figure Lab M3 adjust, compare, lineup, versions and readings.

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

#include "screens/figure_lab/core/m3.hpp"

using namespace rp::dashboard::figure_lab;

namespace {

int g_failures = 0;

void expect(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    ++g_failures;
  }
}

bool near(double a, double b, double eps = 1e-9) { return std::abs(a - b) <= eps; }

}  // namespace

int main() {
  // A27: snap to grade restores identity bust factors and never invents cm.
  {
    FigureProfile p;
    p.band(Band::Bust).width = 1.08;
    const SnapToGrade g = snap_to_grade(p, "medium");
    expect(near(g.profile.band(Band::Bust).width, 1.0), "snap restores bust width");
    expect(g.note.find("medium") != std::string::npos, "snap names the card grade");
    expect(g.note.find("cm") == std::string::npos || g.note.find("no centimetre") != std::string::npos,
           "snap does not invent a centimetre target");
    const SnapToGrade none = snap_to_grade(p, "");
    expect(none.note.find("no grade") != std::string::npos, "missing grade is named");
  }

  // A28: missing reading stays missing; identity snaps.
  {
    const CaliperPill missing = caliper_pill(Band::Waist, 1.04, std::nullopt, std::nullopt, "");
    expect(missing.text.find("no reading") != std::string::npos, "caliper without a span says so");
    const CaliperPill live = caliper_pill(Band::Bust, 1.0, 18.0, 0.4, "large");
    expect(live.snapped, "identity factor snaps to the grade tick");
    expect(live.text.find("large") != std::string::npos, "bust pill names the grade");
    expect(near(snap_factor_to_grade(1.005), 1.0), "near-identity snaps");
  }

  // A29: result comes from sampled spans; front-only has no depth.
  {
    const DragPad pad = drag_pad(Band::Hips, 1.05, 1.02, 20.0, 21.0, std::nullopt, std::nullopt, false,
                                 false, false);
    expect(pad.front_only, "front-only drawing");
    expect(pad.result_width && near(*pad.result_width, 21.0 / 20.0), "result width from samples");
    expect(!pad.result_depth, "no invented depth");
    const DragPad empty = drag_pad(Band::Waist, 1.0, 1.0, std::nullopt, std::nullopt, std::nullopt,
                                   std::nullopt, false, false, true);
    expect(empty.note.find("missing") != std::string::npos, "missing spans are named");
  }

  // A30: silhouette keeps band factors; a pin holds a slider.
  {
    FigureProfile before;
    FigureProfile after = before;
    after.height_scale = 1.05;
    after.band(Band::Waist).width = 1.04;
    PinSet pins;
    const FigureProfile sil = couple_profile(before, after, CoupleMode::Silhouette, pins);
    expect(near(sil.height_scale, 1.05), "silhouette keeps the new height");
    expect(near(sil.band(Band::Waist).width, 1.0), "silhouette keeps waist factor");
    pins.width[1] = true;
    FigureProfile moved = before;
    moved.band(Band::Waist).width = 1.06;
    const FigureProfile pinned = couple_profile(before, moved, CoupleMode::None, pins);
    expect(near(pinned.band(Band::Waist).width, 1.0), "pinned waist stays");
  }

  // A31: identity heat is zero; a hip change lights the hip rows.
  {
    const HeatMap idle = deformation_heat(FigureProfile{});
    expect(!idle.samples.empty() && idle.samples.front().stretch < 1e-9, "identity has no stretch");
    FigureProfile hips;
    hips.band(Band::Hips).width = 1.10;
    const HeatMap hot = deformation_heat(hips);
    bool any = false;
    for (const HeatSample& s : hot.samples) any = any || s.stretch > 0.01;
    expect(any, "hip change produces stretch");
    expect(hot.note.find("not a gate") != std::string::npos, "heat map is feedback");
  }

  // A32: four snapshot slots.
  {
    SnapshotBank bank;
    FigureProfile p;
    p.height_scale = 1.03;
    expect(stash_snapshot(bank, 0, p), "stash slot 1");
    expect(!stash_snapshot(bank, 4, p), "slot 5 is refused");
    const auto got = recall_snapshot(bank, 0);
    expect(got && near(got->height_scale, 1.03), "recall restores the profile");
    expect(!recall_snapshot(bank, 1), "empty slot stays empty");
  }

  // A33 / A34
  {
    const SquintFigure s = squint_figure("testa", 170, true, 150);
    expect(s.display_px == 150 && s.has_art, "squint uses game display height");
    const SquintFigure empty = squint_figure("probe-b", std::nullopt, false);
    expect(empty.note.find("no art") != std::string::npos, "missing art is an empty place");
    const auto slots = turnaround_slots({"front"}, "front", {});
    expect(slots.size() == 5, "five turnaround frames");
    expect(slots[0].present && !slots[1].present, "only the front plate is present");
    expect(slots[1].note.find("missing") != std::string::npos, "missing angle is named");
  }

  // A41 / A42 / A43 / A44
  {
    LightLayer a{"concept", "front", 1.0, true, ""};
    LightLayer b{"side-plate", "side", 0.5, true, ""};
    const auto table = light_table({a, b}, "front");
    expect(table[0].included && !table[1].included, "mismatched angle is left out");
    AlignMarks left;
    left.crown = 10;
    AlignMarks right;
    right.crown = 12;
    const AlignResult al = align_on_peg(left, right, "crown");
    expect(al.matched && al.residual && near(*al.residual, 2.0), "crown residual");
    const AlignResult miss = align_on_peg(left, right, "eye");
    expect(!miss.matched && miss.note.find("missing") != std::string::npos, "missing eye is unmatched");
    expect(bookmark_named("full figure").has_value(), "full figure bookmark");
    expect(near(focal_camera_distance(FocalPreset::Orthographic, 1.7), 0), "ortho has no camera distance");
    expect(focal_camera_distance(FocalPreset::Portrait85, 1.7) >
               focal_camera_distance(FocalPreset::Game35, 1.7),
           "portrait lens sits farther");
    const PerspectivePoint ortho = project_focal(0.2, 1.0, 0.1, 0, 0, 0.85);
    expect(near(ortho.x, 0.2) && near(ortho.y, 1.0), "ortho projection is identity in x/y");
    const auto same = height_scales({{"testa", 170.0}, {"probe-b", 160.0}}, HeightMode::Same);
    expect(near(same[0].draw_scale, 1.0) && near(same[1].draw_scale, 1.0), "same height");
    const auto real = height_scales({{"testa", 170.0}, {"probe-b", std::nullopt}}, HeightMode::Real);
    expect(real[1].note.find("TBD") != std::string::npos, "missing card height is named");
  }

  // A48 / A12 / Q7 / A49
  {
    LineupFigure a;
    a.id = "testa";
    a.name = "Test A";
    a.card_height_cm = 170;
    a.lineup_height_cm = 180;
    a.has_art = true;
    LineupFigure b;
    b.id = "probe-b";
    b.has_art = false;
    LineupStage stage = build_lineup({a, b}, 0.62);
    expect(stage.figures[1].empty_place, "no art keeps an empty place");
    expect(stage.figures[0].height_diff.find("Neither side is edited") != std::string::npos,
           "Q7 shows the difference");
    expect(stage.figures[0].bust_grade == "no target", "no invented bust target");
    stage = copy_station(stage, 0.70);
    expect(near(stage.figures[0].station, 0.70) && near(stage.figures[1].station, 0.70),
           "A12 copies the station fraction");
    const NeighbourGhost g = neighbour_ghost("probe-b", 160, 170);
    expect(g.note.find("Eye marks are missing") != std::string::npos, "missing eye marks are named");
  }

  // A53 / A54 / A55
  {
    const DriftChart mixed = onion_drift({{"v1", "base", 18.0}, {"v2", "storm", 18.2}});
    expect(mixed.banner.find("one form") != std::string::npos, "mixed forms refuse drift");
    const auto forms = forms_strip({{"base", 170.0, ""}, {"storm", std::nullopt, ""}});
    expect(forms[1].note.find("TBD") != std::string::npos, "form without height is TBD");
    const auto angles = angle_strip({{"front", 0.72, 0.62, 0.52, ""}, {"side", std::nullopt, std::nullopt,
                                                                      std::nullopt, ""}});
    expect(angles[1].note.find("missing") != std::string::npos, "angle without marks says so");
  }

  // A18 / A19 / A20 / A21 / Q5
  {
    const GaugeReading g = station_gauge(Band::Waist, "", 17.5, std::nullopt);
    expect(g.tick == "no target", "waist gauge has no invented target");
    const GaugeReading miss = station_gauge(Band::Bust, "medium", std::nullopt, std::nullopt);
    expect(miss.note.find("not measured") != std::string::npos, "missing envelope is named");
    const LoopReading loop = section_loop(Band::Hips, 0.22, 0.16, 0.60, true);
    expect(!loop.estimated_ellipse && loop.perimeter, "mesh loop");
    const LoopReading flat = section_loop(Band::Hips, 0.22, std::nullopt, std::nullopt, false);
    expect(flat.note.find("depth missing") != std::string::npos, "2D without depth says so");
    StatureChain chain;
    chain.crown = 10;
    const StatureReading st = stature_ruler(chain);
    expect(st.note.find("missing") != std::string::npos, "missing chain marks are named");
    const ClothingAllowance cloth = clothing_allowance(20, 24, false);
    expect(cloth.single_outline, "no segmentation stays single outline");
    FigureProfile after;
    after.band(Band::Hips).width = 1.04;
    const CardDiff diff = proposal_card_diff("testa", FigureProfile{}, after);
    expect(!diff.wrote_card, "Q5 never writes the card");
    expect(!diff.fields.empty() && diff.note.find("not written") != std::string::npos, "diff is for review");
  }

  if (g_failures) {
    std::cerr << g_failures << " check(s) failed\n";
    return 1;
  }
  std::cout << "figure_lab_m3_tests: all checks passed\n";
  return 0;
}
