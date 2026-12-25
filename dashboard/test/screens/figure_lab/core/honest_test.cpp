// Qt-free ctest for Figure Lab M2 honest-number rules.

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

#include "screens/figure_lab/core/honest.hpp"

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
  // A03: a hash mismatch is stale marks.
  {
    LandmarkMeta stored;
    stored.sha256 = std::string(64, 'a');
    stored.width = 200;
    stored.height = 400;
    expect(landmark_stale_reason(stored, stored.sha256, 200, 400).empty(), "matching hash is fresh");
    const std::string stale = landmark_stale_reason(stored, std::string(64, 'b'), 200, 400);
    expect(stale.find("stale marks") != std::string::npos, "hash mismatch is stale marks");
    const std::string sized = landmark_stale_reason(stored, stored.sha256, 201, 400);
    expect(sized.find("stale marks") != std::string::npos, "size mismatch is stale marks");
  }

  // A05: mixed poses split into groups and refuse a ranking.
  {
    const std::vector<AssetTag> mixed{{"testa", "base", "front"}, {"probe-b", "base", "lunge"}};
    expect(mixed_pose_or_form(mixed), "front and lunge are mixed");
    expect(ranking_banner(mixed) == "scores are not a ranking", "banner when mixed");
    expect(group_by_pose_form(mixed).size() == 2, "two pose groups");
    const std::vector<AssetTag> same{{"testa", "base", "front"}, {"probe-b", "base", "front"}};
    expect(!mixed_pose_or_form(same) && ranking_banner(same).empty(), "same pose: ranking allowed as a display");
    expect(!drift_block_reason({"testa", "base", "front"}, {"testa", "storm", "front"}).empty(),
           "drift stays inside one form");
  }

  // A06: dropouts are named and the average is a range with them at zero.
  {
    const auto r = disclose_dropouts({{"testa", 0.8, ""}, {"probe-b", std::nullopt, "hidden span"},
                                      {"probe-c", 0.6, ""}});
    expect(r.kept == 2 && r.printed_average && near(*r.printed_average, 0.7), "printed average of kept");
    expect(r.dropped.size() == 1 && r.dropped[0].find("probe-b") != std::string::npos, "names the dropout");
    expect(r.grey_places.size() == 1, "grey place for the figure with no span");
    expect(near(r.range_low, (0.8 + 0.6 + 0.0) / 3.0), "range puts the dropout back at zero");
  }

  // A07: a one-pixel nudge that can flip the order is a tie.
  {
    const FlipResult close = flip_test(0.40, 0.41, 0.01);
    expect(close.tie, "close scores are a tie under a 0.01 nudge");
    const FlipResult clear = flip_test(0.10, 0.40, 0.01);
    expect(!clear.tie && clear.winner == "a", "a clear gap keeps a winner");
    const FlipResult pose = flip_test(0.2, 0.5, 0.01, true);
    expect(pose.recheck_edge == "pose" || pose.tie, "pose-only flip uses the pose result");
  }

  // A08: verdicts are generated from the three scores.
  {
    const std::string v = generated_verdict({0.01, 0.03, 0.08});
    expect(v.find("pose") != std::string::npos && v.find("head") != std::string::npos &&
               v.find("shape") != std::string::npos,
           "verdict names pose, head and shape");
    expect(v.find("close") != std::string::npos && v.find("drifts") != std::string::npos,
           "verdict words come from the numbers");
  }

  // A09 / A10
  {
    const HalfSpans h = half_spans(-0.10, 0.16);
    expect(near(h.left, 0.10) && near(h.right, 0.16) && h.carries == "right", "right half carries");
    const BodyEnvelope missing = body_vs_envelope(0.20, 0.28, false);
    expect(missing.single_outline && missing.label == "single outline", "no mask: single outline");
    const BodyEnvelope split = body_vs_envelope(0.20, 0.28, true);
    expect(!split.single_outline && near(split.body, 0.20) && near(split.envelope, 0.28),
           "with segmentation, body and envelope stay apart");
  }

  // A13 / A15 / A16
  {
    expect(camera_on_preset(0.5, 0.0) && !camera_on_preset(12.0, 0.0), "camera lock around the preset");
    const auto ph = percent_h_per_pixel(400);
    expect(ph && near(*ph, 0.25), "400 px figure: 0.25 %H per pixel");
    expect(tolerance_corridor(0.50, 0.51, 0.02, Confidence::Good) == Corridor::Within, "within ±2 %H");
    expect(tolerance_corridor(0.50, 0.525, 0.02, Confidence::Good) == Corridor::Borderline, "borderline");
    expect(tolerance_corridor(0.50, 0.56, 0.02, Confidence::Good) == Corridor::Drift, "drift");
    expect(tolerance_corridor(0.50, 0.56, 0.02, Confidence::Low) == Corridor::Grey, "low confidence is grey");
    ProportionInput in;
    in.height = 1.70;
    in.head = 0.2125;
    in.bust_span = 0.32;
    in.waist_span = 0.24;
    in.hips_span = 0.34;
    in.shoulder_span = 0.36;
    in.underbust = 0.28;
    in.shoulder = 1.40;
    in.hips = 0.90;
    in.ankle = 0.08;
    in.heel_offset = 0.06;
    const ProportionReadout on = proportion_readout(in, true);
    const ProportionReadout off = proportion_readout(in, false);
    expect(on.head_units && near(*on.head_units, 8.0, 1e-6), "eight head units");
    expect(on.waist_to_hip && near(*on.waist_to_hip, 0.24 / 0.34), "waist to hip");
    expect(near(off.stature, 1.64), "heels off subtracts the heel offset");
  }

  // A26 / A45 / Q7
  {
    ProposalShot shot;
    shot.image_sha256 = std::string(64, 'c');
    shot.mesh_sha256 = std::string(64, 'd');
    expect(replay_shot(shot, shot.image_sha256, shot.mesh_sha256).can_replay, "matching hashes replay");
    expect(!replay_shot(shot, std::string(64, 'e'), shot.mesh_sha256).can_replay, "changed art cannot replay");
    MakerReading a{"testa", "alpha", "base", "front", 0.10};
    MakerReading b{"testa", "beta", "base", "lunge", 0.11};
    const MakerCompare cmp = compare_makers(a, b, 0.02);
    expect(cmp.banner == "scores are not a ranking", "mixed pose comparison is not a ranking");
    expect(cmp.flip.tie, "close maker scores tie under the flip test");
    const std::string diff = height_difference_text(170.0, 181.0, 178.0);
    expect(diff.find("Neither side is edited") != std::string::npos, "Q7 shows the difference only");
    expect(diff.find("lineup table") != std::string::npos, "Q7 names the lineup table");
  }

  if (g_failures) {
    std::cerr << g_failures << " failure(s)\n";
    return 1;
  }
  return 0;
}
