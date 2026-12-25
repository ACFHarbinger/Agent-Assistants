// Qt-free ctest for Figure Lab M4 proxy notes, blend, handoff, held-out angle, ghost,
// wire vs texture, ripple, mannequins and plates.

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

#include "screens/figure_lab/core/m4.hpp"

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

MeasuredSpans sample_spans(double h, double bust, double waist, double hips) {
  MeasuredSpans s;
  s.height = h;
  s.bust_w = bust;
  s.waist_w = waist;
  s.hip_w = hips;
  s.unit = "units";
  return s;
}

}  // namespace

int main() {
  // A36: missing height is named; residual uses measured spans only.
  {
    MeasuredSpans empty;
    const ProxyFitNote none = proxy_fit_note(empty, empty);
    expect(!none.fitted, "no height: proxy not fitted");
    expect(none.note.find("not measured") != std::string::npos, "missing height is named");
    expect(none.licence.find("hand-made") != std::string::npos, "licence is hand-made");
    MeasuredSpans m = sample_spans(1.7, 0.32, 0.26, 0.34);
    MeasuredSpans p = sample_spans(1.7, 0.33, 0.26, 0.34);
    const ProxyFitNote fit = proxy_fit_note(m, p);
    expect(fit.fitted && fit.residual, "residual from measured spans");
    expect(*fit.residual > 0, "nonzero residual when bust differs");
  }

  // A37: missing reference is named; blend uses captured spans only.
  {
    std::array<BlendRef, 3> refs{};
    refs[0] = {"ref-a", sample_spans(1.7, 0.30, 0.24, 0.32), true};
    refs[1] = {"ref-b", sample_spans(1.6, 0.34, 0.28, 0.36), true};
    refs[2] = {"ref-c", {}, false};
    const BlendResult mix = blend_references(refs, {0.5, 0.5, 0.0}, {});
    expect(mix.mixed.waist_w && near(*mix.mixed.waist_w, 0.26), "blend waist of two measured refs");
    expect(!mix.missing.empty(), "unmeasured third reference is named");
    std::array<BlendRef, 3> empty_refs{};
    const BlendResult none = blend_references(empty_refs, {1, 0, 0}, {});
    expect(none.note.find("not measured") != std::string::npos, "empty blend says not measured");
    BlendRef live{"live", sample_spans(1.7, 0.30, 0.24, 0.32), true};
    FigureProfile cur;
    const MatchReference matched = match_this_reference(cur, live.spans, refs[1]);
    expect(matched.applied, "match applies measured ratios");
    expect(matched.profile.band(Band::Waist).width > 1.0, "wider reference waist raises the factor");
    BlendRef missing{"none", {}, false};
    const MatchReference refused = match_this_reference(cur, live.spans, missing);
    expect(!refused.applied, "unmeasured reference is not matched");
  }

  // A38: handoff is a proposal.
  {
    FigureProfile before;
    FigureProfile after = before;
    after.band(Band::Hips).width = 1.04;
    MeasuredSpans a = sample_spans(1.7, 0.32, 0.26, 0.34);
    MeasuredSpans b = sample_spans(1.7, 0.32, 0.26, 0.35);
    const HandoffCard card = proportion_handoff("testa", before, after, a, b);
    expect(!card.wrote_card, "handoff does not write a card");
    expect(card.json.find("wrote_card\":false") != std::string::npos, "json says the card is not written");
    expect(card.instructions.find("proposal") != std::string::npos, "instructions say proposal");
    expect(card.note.find("not written") != std::string::npos, "note says the card is not written");
  }

  // A46: missing three-quarter is named.
  {
    const HeldOutAngle miss = held_out_angle(0.30, 0.22, std::nullopt);
    expect(!miss.revealed, "missing three-quarter is not revealed");
    expect(miss.note.find("missing") != std::string::npos, "missing angle is named");
    const HeldOutAngle ok = held_out_angle(0.30, 0.22, 0.27);
    expect(ok.revealed && ok.residual, "held-out residual when the angle exists");
  }

  // A22: missing chain marks stay missing.
  {
    PoseChain empty;
    const PoseGhost g = pose_corrected_ghost(empty);
    expect(!g.drawn, "ghost not drawn without marks");
    expect(g.note.find("missing") != std::string::npos, "missing marks are named");
    PoseChain full;
    full.crown = 170;
    full.neck = 150;
    full.waist = 105;
    full.hip = 88;
    full.knee = 48;
    full.ankle = 8;
    full.floor = 0;
    const PoseGhost drawn = pose_corrected_ghost(full);
    expect(drawn.drawn, "ghost drawn from stored marks");
    expect(drawn.note.find("correction") != std::string::npos, "ghost is labelled correction");
  }

  // A23: missing texture is named.
  {
    const SpanGap gap = wire_vs_texture(0.30, 0.33, true);
    expect(gap.gap && near(*gap.gap, 0.03), "gap is texture minus wire");
    const SpanGap no2d = wire_vs_texture(std::nullopt, std::nullopt, false);
    expect(no2d.note.find("line layer") != std::string::npos, "2D without a line layer says so");
  }

  // A50 / A51 / A52 / A35 / A57
  {
    const SyncedYaw yaw = synced_turntable(45, {"testa"}, {"probe_b"});
    expect(yaw.models_shown == 1, "one loaded model");
    expect(!yaw.missing.empty(), "unloaded model is named");
    std::vector<RippleFigure> cast{{"testa", 170, false}, {"probe_b", 160, false}};
    const CastRipple ripple = cast_ripple(cast, "testa", 1.05);
    expect(!ripple.wrote, "ripple writes nothing");
    expect(ripple.edited_height_cm && near(*ripple.edited_height_cm, 178.5), "edit scales card height");
    const MannequinPlace man = empty_cell_mannequin("short", "athletic", std::nullopt);
    expect(man.placed && !man.height_cm, "empty cell has no invented height");
    expect(man.note.find("no card height") != std::string::npos, "missing height is named");
    const HeightSplit split = spend_extra_height(10.0, 0.4, std::nullopt);
    expect(!split.legs, "divider waits for a knee mark");
    const HeightSplit ok = spend_extra_height(10.0, 0.4, 48.0);
    expect(ok.legs && near(*ok.legs, 4.0), "divider uses the given extra height");
    expect(turnaround_plate_names().size() == 7, "plate names include ticks");
  }

  if (g_failures) {
    std::cerr << g_failures << " failure(s)\n";
    return 1;
  }
  std::cout << "figure_lab_m4_tests ok\n";
  return 0;
}
