#include "screens/figure_lab/core/honest.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <sstream>

namespace rp::dashboard::figure_lab {

std::string landmark_stale_reason(const LandmarkMeta& stored, const std::string& sha256, int width,
                                  int height) {
  std::string why;
  if (!stored.sha256.empty() && !sha256.empty() && stored.sha256 != sha256) {
    why = "stale marks: the stored sha256 does not match this asset";
  }
  if (stored.width > 0 && stored.height > 0 && width > 0 && height > 0 &&
      (stored.width != width || stored.height != height)) {
    if (!why.empty()) why += "; ";
    why += why.empty() ? "stale marks: the stored image size does not match" : "the stored image size does not match";
    if (why.find("stale marks") == std::string::npos) why = "stale marks: " + why;
  }
  return why;
}

std::vector<PoseFormGroup> group_by_pose_form(const std::vector<AssetTag>& assets) {
  std::map<std::pair<std::string, std::string>, PoseFormGroup> groups;
  for (const AssetTag& a : assets) {
    const auto key = std::make_pair(a.form.empty() ? std::string("base") : a.form,
                                    a.pose.empty() ? std::string("unknown") : a.pose);
    PoseFormGroup& g = groups[key];
    g.form = key.first;
    g.pose = key.second;
    g.ids.push_back(a.id);
  }
  std::vector<PoseFormGroup> out;
  out.reserve(groups.size());
  for (auto& kv : groups) out.push_back(std::move(kv.second));
  return out;
}

bool mixed_pose_or_form(const std::vector<AssetTag>& assets) {
  return group_by_pose_form(assets).size() > 1;
}

std::string ranking_banner(const std::vector<AssetTag>& assets) {
  if (!mixed_pose_or_form(assets)) return {};
  return "scores are not a ranking";
}

std::string drift_block_reason(const AssetTag& a, const AssetTag& b) {
  const std::string fa = a.form.empty() ? "base" : a.form;
  const std::string fb = b.form.empty() ? "base" : b.form;
  if (fa == fb) return {};
  return "drift is computed only within one form";
}

DropoutReport disclose_dropouts(const std::vector<SpanScore>& scores) {
  DropoutReport r;
  double sum = 0;
  double with_zeros = 0;
  int n = 0;
  for (const SpanScore& s : scores) {
    if (s.span) {
      sum += *s.span;
      with_zeros += *s.span;
      ++r.kept;
    } else {
      ++n;
      r.grey_places.push_back(s.id);
      const std::string reason = s.drop_reason.empty() ? "no usable span" : s.drop_reason;
      r.dropped.push_back(s.id + ": " + reason);
    }
  }
  if (r.kept > 0) r.printed_average = sum / r.kept;
  const int total = r.kept + n;
  if (total > 0) {
    r.range_low = with_zeros / total;  // dropouts at zero
    r.range_high = r.printed_average.value_or(0);
    if (r.range_low > r.range_high) std::swap(r.range_low, r.range_high);
  }
  return r;
}

FlipResult flip_test(double score_a, double score_b, double nudge, bool pose_only) {
  FlipResult r;
  r.score_a = score_a;
  r.score_b = score_b;
  const double n = std::abs(nudge);
  const bool a_wins = score_a < score_b;  // smaller error is closer
  const bool order_flips = (score_a + n >= score_b - n) && (score_b + n >= score_a - n);
  if (order_flips || std::abs(score_a - score_b) <= 2 * n) {
    r.tie = true;
    r.recheck_edge = std::abs(score_a - score_b) <= n ? "both endpoints" : (a_wins ? "b" : "a");
    return r;
  }
  r.winner = a_wins ? "a" : "b";
  r.recheck_edge = a_wins ? "b" : "a";
  if (pose_only) r.recheck_edge = "pose";
  return r;
}

std::string generated_verdict(const SplitScores& scores) {
  std::ostringstream os;
  auto piece = [&](const char* name, const std::optional<double>& v) {
    os << name << " ";
    if (!v) {
      os << "has no score";
    } else if (*v <= 0.02) {
      os << "is close";
    } else if (*v <= 0.05) {
      os << "drifts a little";
    } else {
      os << "drifts";
    }
  };
  piece("pose", scores.pose);
  os << "; ";
  piece("head", scores.head);
  os << "; ";
  piece("shape", scores.shape);
  os << ".";
  return os.str();
}

HalfSpans half_spans(double min_x, double max_x, double centre_x) {
  HalfSpans h;
  h.left = std::max(0.0, centre_x - min_x);
  h.right = std::max(0.0, max_x - centre_x);
  h.gap = std::abs(h.left - h.right);
  if (h.gap <= 1e-9 * std::max(1.0, h.left + h.right)) {
    h.carries = "both";
  } else {
    h.carries = h.left > h.right ? "left" : "right";
  }
  return h;
}

BodyEnvelope body_vs_envelope(double body, double envelope, bool segmentation_present) {
  BodyEnvelope b;
  b.body = body;
  b.envelope = envelope;
  if (!segmentation_present) {
    b.single_outline = true;
    b.body = envelope;
    b.label = "single outline";
    return b;
  }
  b.label = "body";
  return b;
}

bool camera_on_preset(double yaw_deg, double preset_yaw_deg, double lock_deg) {
  double d = std::fmod(yaw_deg - preset_yaw_deg, 360.0);
  if (d > 180) d -= 360;
  if (d < -180) d += 360;
  return std::abs(d) <= lock_deg;
}

std::optional<double> percent_h_per_pixel(double crown_to_floor_px) {
  if (crown_to_floor_px <= 0) return std::nullopt;
  return 100.0 / crown_to_floor_px;
}

const char* corridor_name(Corridor c) {
  switch (c) {
    case Corridor::Within: return "within";
    case Corridor::Borderline: return "borderline";
    case Corridor::Drift: return "drift";
    case Corridor::Grey: return "grey";
  }
  return "?";
}

Corridor tolerance_corridor(double measured, double target, double tolerance, Confidence confidence) {
  if (confidence != Confidence::Good) return Corridor::Grey;
  const double d = std::abs(measured - target);
  if (d <= tolerance) return Corridor::Within;
  if (d <= 1.5 * tolerance) return Corridor::Borderline;
  return Corridor::Drift;
}

namespace {
std::optional<double> ratio(double a, double b) {
  if (a <= 0 || b <= 0) return std::nullopt;
  return a / b;
}
}  // namespace

ProportionReadout proportion_readout(const ProportionInput& in, bool heels_on) {
  ProportionReadout r;
  r.stature = in.height - (heels_on ? 0.0 : std::max(0.0, in.heel_offset));
  if (in.head > 0 && r.stature > 0) r.head_units = r.stature / in.head;
  r.waist_to_hip = ratio(in.waist_span, in.hips_span);
  r.bust_to_waist = ratio(in.bust_span, in.waist_span);
  r.bust_to_underbust = ratio(in.bust_span, in.underbust);
  r.shoulder_to_hip = ratio(in.shoulder_span, in.hips_span);
  const double torso = in.shoulder - in.hips;
  const double leg = in.hips - in.ankle;
  r.leg_to_torso = ratio(leg, torso);
  return r;
}

ReplayCheck replay_shot(const ProposalShot& shot, const std::string& image_sha256,
                        const std::string& mesh_sha256) {
  ReplayCheck c;
  if (!shot.image_sha256.empty() && !image_sha256.empty() && shot.image_sha256 != image_sha256) {
    c.reason = "the art has changed since this proposal; the shot cannot be replayed";
    return c;
  }
  if (!shot.mesh_sha256.empty() && !mesh_sha256.empty() && shot.mesh_sha256 != mesh_sha256) {
    c.reason = "the mesh has changed since this proposal; the shot cannot be replayed";
    return c;
  }
  c.can_replay = true;
  return c;
}

MakerCompare compare_makers(const MakerReading& a, const MakerReading& b, double nudge) {
  MakerCompare c;
  const std::vector<AssetTag> tags{{a.id, a.form, a.pose}, {b.id, b.form, b.pose}};
  c.groups = group_by_pose_form(tags);
  c.banner = ranking_banner(tags);
  c.flip = flip_test(a.shape_score, b.shape_score, nudge);
  SplitScores s;
  s.shape = std::abs(a.shape_score - b.shape_score);
  c.verdict = generated_verdict(s);
  if (!c.banner.empty()) c.verdict = c.banner + ". " + c.verdict;
  if (c.flip.tie) c.verdict += " The flip test says tie.";
  return c;
}

std::string height_difference_text(std::optional<double> card_cm, std::optional<double> model_cm,
                                   std::optional<double> lineup_cm) {
  std::ostringstream os;
  os.setf(std::ios::fixed);
  os.precision(1);
  bool any = false;
  if (card_cm && model_cm) {
    os << "model " << *model_cm << " cm, card " << *card_cm << " cm (" << (*model_cm - *card_cm)
       << " cm)";
    any = true;
  }
  if (card_cm && lineup_cm) {
    if (any) os << "; ";
    os << "lineup table " << *lineup_cm << " cm, card " << *card_cm << " cm ("
       << (*lineup_cm - *card_cm) << " cm)";
    any = true;
  }
  if (!any) return "no height difference to show";
  os << ". Neither side is edited.";
  return os.str();
}

}  // namespace rp::dashboard::figure_lab
