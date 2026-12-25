#include "screens/figure_lab/core/m3.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace rp::dashboard::figure_lab {
namespace {

constexpr double kPi = 3.14159265358979323846;

std::string fmt(double v, int digits = 2) {
  std::ostringstream os;
  os.setf(std::ios::fixed);
  os.precision(digits);
  os << v;
  return os.str();
}

double clamp_factor(double v) { return std::clamp(v, 0.85, 1.15); }

}  // namespace

SnapToGrade snap_to_grade(FigureProfile profile, const std::string& bust_grade) {
  SnapToGrade out;
  out.profile = profile;
  out.profile.band(Band::Bust).width = 1.0;
  out.profile.band(Band::Bust).depth = 1.0;
  if (bust_grade.empty()) {
    out.note = "no grade: bust restored to the locked art; cards hold no centimetre target";
  } else {
    out.note = "snap to grade " + bust_grade + ": bust restored to the locked art; no centimetre target";
  }
  return out;
}

double snap_factor_to_grade(double factor, double eps) {
  return std::abs(factor - 1.0) <= eps ? 1.0 : factor;
}

CaliperPill caliper_pill(Band band, double factor, std::optional<double> measured_pct_h,
                         std::optional<double> cm_per_unit, const std::string& bust_grade) {
  CaliperPill p;
  p.snapped = std::abs(factor - 1.0) <= 0.01;
  p.warm = !p.snapped;
  if (!measured_pct_h) {
    p.text = std::string(band_name(band)) + ": no reading";
    return p;
  }
  const double delta_pct = (*measured_pct_h) * (factor - 1.0);
  std::ostringstream os;
  os.setf(std::ios::fixed);
  os.precision(2);
  os << band_name(band) << " " << (delta_pct >= 0 ? "+" : "") << delta_pct << " %H";
  if (cm_per_unit && *cm_per_unit > 0) {
    os << " (scale present; span cm stays on the reading line)";
  }
  if (band == Band::Bust) {
    os << "  grade: " << (bust_grade.empty() ? "no grade" : bust_grade);
  } else {
    os << "  no target";
  }
  if (p.snapped) os << "  snapped to grade tick";
  p.text = os.str();
  return p;
}

DragPad drag_pad(Band band, double request_width, double request_depth,
                 std::optional<double> before_width, std::optional<double> after_width,
                 std::optional<double> before_depth, std::optional<double> after_depth,
                 bool pin_width, bool pin_depth, bool has_side) {
  DragPad pad;
  pad.request_width = request_width;
  pad.request_depth = request_depth;
  pad.pin_width = pin_width;
  pad.pin_depth = pin_depth;
  pad.front_only = !has_side;
  if (before_width && after_width && *before_width > 0) {
    pad.result_width = *after_width / *before_width;
  }
  if (has_side && before_depth && after_depth && *before_depth > 0) {
    pad.result_depth = *after_depth / *before_depth;
  }
  std::ostringstream os;
  os << band_name(band) << " pad: request W " << fmt(request_width);
  if (pad.result_width) os << " result W " << fmt(*pad.result_width);
  else os << " result W missing";
  if (pad.front_only) {
    os << "; front-only drawing: horizontal track, no depth";
  } else {
    os << " request D " << fmt(request_depth);
    if (pad.result_depth) os << " result D " << fmt(*pad.result_depth);
    else os << " result D missing";
  }
  os << ". Spans stay separate from circumference.";
  pad.note = os.str();
  return pad;
}

FigureProfile couple_profile(const FigureProfile& before, const FigureProfile& after,
                             CoupleMode mode, const PinSet& pins) {
  FigureProfile out = after;
  if (pins.height) out.height_scale = before.height_scale;
  for (Band b : kBands) {
    const auto i = static_cast<std::size_t>(b);
    if (pins.width[i]) out.band(b).width = before.band(b).width;
    if (pins.depth[i]) out.band(b).depth = before.band(b).depth;
  }
  if (mode == CoupleMode::Silhouette && !pins.height &&
      std::abs(after.height_scale - before.height_scale) > 1e-9) {
    // Silhouette ratios stay: band factors are unchanged by a height move.
    for (Band b : kBands) {
      const auto i = static_cast<std::size_t>(b);
      if (!pins.width[i]) out.band(b).width = before.band(b).width;
      if (!pins.depth[i]) out.band(b).depth = before.band(b).depth;
    }
    if (!pins.height) out.height_scale = after.height_scale;
  }
  if (mode == CoupleMode::Adjacent) {
    for (Band moved : kBands) {
      const auto mi = static_cast<std::size_t>(moved);
      const double dw = after.band(moved).width - before.band(moved).width;
      const double dd = after.band(moved).depth - before.band(moved).depth;
      if (std::abs(dw) < 1e-9 && std::abs(dd) < 1e-9) continue;
      for (Band other : kBands) {
        if (other == moved) continue;
        const auto oi = static_cast<std::size_t>(other);
        const double dist = std::abs(before.band_at[mi] - before.band_at[oi]);
        const double fall = before.falloff > 1e-6 ? before.falloff : 0.07;
        if (dist >= fall * 2.0) continue;
        const double w = std::max(0.0, 1.0 - dist / (fall * 2.0));
        if (!pins.width[oi]) out.band(other).width = clamp_factor(before.band(other).width + dw * w * 0.5);
        if (!pins.depth[oi]) out.band(other).depth = clamp_factor(before.band(other).depth + dd * w * 0.5);
      }
    }
  }
  return out;
}

HeatMap deformation_heat(const FigureProfile& profile, int rows) {
  HeatMap heat;
  const int n = std::max(2, rows);
  heat.samples.reserve(static_cast<std::size_t>(n));
  double face = 0, hands = 0, feet = 0;
  for (int i = 0; i < n; ++i) {
    const double t = static_cast<double>(i) / static_cast<double>(n - 1);
    const BandScale s = scale_at(profile, t);
    HeatSample sample;
    sample.t = t;
    sample.stretch = std::max({std::abs(s.width - 1.0), std::abs(s.depth - 1.0),
                               std::abs(profile.height_scale - 1.0)});
    heat.samples.push_back(sample);
    if (t >= 0.88) face = std::max(face, sample.stretch);
    if (t >= 0.45 && t <= 0.70) hands = std::max(hands, sample.stretch);
    if (t <= 0.08) feet = std::max(feet, sample.stretch);
  }
  heat.face_pinned = face < 0.02;
  heat.hands_pinned = hands < 0.04;
  heat.feet_pinned = feet < 0.02 && std::abs(profile.height_scale - 1.0) < 0.02;
  std::ostringstream os;
  os << "heat map from the FigureProfile warp";
  if (!heat.face_pinned) os << "; face is stretching";
  if (!heat.hands_pinned) os << "; hands are stretching";
  if (!heat.feet_pinned) os << "; feet are stretching";
  os << ". Feedback only, not a gate.";
  heat.note = os.str();
  return heat;
}

bool stash_snapshot(SnapshotBank& bank, int slot, const FigureProfile& profile) {
  if (slot < 0 || slot >= kMaxSnapshots) return false;
  bank.stash[static_cast<std::size_t>(slot)] = profile;
  return true;
}

std::optional<FigureProfile> recall_snapshot(const SnapshotBank& bank, int slot) {
  if (slot < 0 || slot >= kMaxSnapshots) return std::nullopt;
  return bank.stash[static_cast<std::size_t>(slot)];
}

SquintFigure squint_figure(const std::string& id, std::optional<double> height_cm, bool has_art,
                           int display_px) {
  SquintFigure s;
  s.id = id;
  s.height_cm = height_cm;
  s.display_px = std::clamp(display_px, kSquintMinPx, kSquintMaxPx);
  s.has_art = has_art;
  if (!has_art) s.note = id + ": no art; empty squint place";
  else if (!height_cm) s.note = id + ": silhouette at " + std::to_string(s.display_px) + " px; card height TBD";
  else s.note = id + ": silhouette at " + std::to_string(s.display_px) + " px";
  return s;
}

std::vector<AngleSlot> turnaround_slots(const std::vector<std::string>& present_angles,
                                        const std::string& current_pose,
                                        const std::vector<std::pair<std::string, std::string>>& plate_poses) {
  static const char* kAngles[] = {"front", "side", "back", "three-quarter left", "three-quarter right"};
  std::vector<AngleSlot> out;
  for (const char* angle : kAngles) {
    AngleSlot slot;
    slot.angle = angle;
    slot.pose = current_pose;
    slot.present = std::find(present_angles.begin(), present_angles.end(), slot.angle) != present_angles.end();
    if (!slot.present) {
      slot.note = "missing angle";
    } else {
      for (const auto& pp : plate_poses) {
        if (pp.first == slot.angle && !current_pose.empty() && !pp.second.empty() && pp.second != current_pose) {
          slot.note = "pose mismatch: not ghosted onto each other";
          slot.pose = pp.second;
        }
      }
    }
    out.push_back(slot);
  }
  return out;
}

std::vector<LightLayer> light_table(const std::vector<LightLayer>& layers, const std::string& peg_angle) {
  std::vector<LightLayer> out;
  for (LightLayer layer : layers) {
    if (!peg_angle.empty() && !layer.angle.empty() && layer.angle != peg_angle) {
      layer.included = false;
      layer.note = "no matching angle: left out, not warped in";
    } else {
      layer.included = true;
    }
    out.push_back(layer);
  }
  return out;
}

AlignResult align_on_peg(const AlignMarks& a, const AlignMarks& b, const std::string& peg) {
  AlignResult r;
  auto pick = [&](const AlignMarks& m) -> std::optional<double> {
    if (peg == "crown") return m.crown;
    if (peg == "eye" || peg == "eyes") return m.eye;
    if (peg == "floor" || peg == "soles") return m.floor;
    if (peg == "bust" || peg == "bust line" || peg == "neck") return m.bust;
    return std::nullopt;
  };
  const auto pa = pick(a);
  const auto pb = pick(b);
  if (!pa || !pb) {
    r.note = "unmatched: " + peg + " mark is missing";
    return r;
  }
  r.matched = true;
  r.residual = *pb - *pa;
  r.note = "aligned on " + peg + "; residual " + fmt(*r.residual, 2);
  return r;
}

std::vector<CropBookmark> default_bookmarks() {
  return {{"eyes", 0.88, 1.0}, {"bust line", 0.68, 0.76}, {"hem", 0.35, 0.55}, {"full figure", 0.0, 1.0}};
}

std::optional<CropBookmark> bookmark_named(const std::string& name) {
  for (const CropBookmark& b : default_bookmarks()) {
    if (b.name == name) return b;
  }
  return std::nullopt;
}

const char* focal_name(FocalPreset p) {
  switch (p) {
    case FocalPreset::Orthographic: return "orthographic";
    case FocalPreset::Game35: return "game 35 mm";
    case FocalPreset::Portrait85: return "portrait 85 mm";
  }
  return "?";
}

double focal_camera_distance(FocalPreset p, double figure_height) {
  if (p == FocalPreset::Orthographic || figure_height <= 0) return 0;
  // Longer lens, farther camera. Distances are in figure heights, not invented measurements.
  const double heights = p == FocalPreset::Portrait85 ? 8.0 : 3.2;
  return heights * figure_height;
}

PerspectivePoint project_focal(double x, double y, double z, double yaw_deg, double camera_distance,
                               double look_y) {
  const double r = yaw_deg * kPi / 180.0;
  const double xr = x * std::cos(r) - z * std::sin(r);
  const double depth = x * std::sin(r) + z * std::cos(r);
  PerspectivePoint p;
  if (camera_distance <= 0) {
    p.x = xr;
    p.y = y;
    return p;
  }
  const double denom = std::max(0.05, camera_distance - depth);
  const double k = camera_distance / denom;
  p.x = xr * k;
  p.y = look_y + (y - look_y) * k;
  return p;
}

std::vector<HeightScale> height_scales(const std::vector<std::pair<std::string, std::optional<double>>>& figures,
                                       HeightMode mode) {
  double tallest = 0;
  for (const auto& f : figures) {
    if (f.second && *f.second > tallest) tallest = *f.second;
  }
  std::vector<HeightScale> out;
  for (const auto& f : figures) {
    HeightScale s;
    s.id = f.first;
    s.height_cm = f.second;
    if (mode == HeightMode::Same) {
      s.draw_scale = 1.0;
      s.note = f.first + ": same height (shape compare)";
    } else if (!f.second) {
      s.draw_scale = 1.0;
      s.note = f.first + ": card height TBD; real-height scale missing";
    } else if (tallest <= 0) {
      s.draw_scale = 1.0;
      s.note = f.first + ": no card height on the lineup";
    } else {
      s.draw_scale = *f.second / tallest;
      s.note = f.first + ": real height " + fmt(*f.second, 0) + " cm";
    }
    out.push_back(s);
  }
  return out;
}

LineupStage build_lineup(const std::vector<LineupFigure>& in, double station) {
  LineupStage stage;
  stage.figures = in;
  for (LineupFigure& f : stage.figures) {
    f.station = station;
    f.empty_place = !f.has_art;
    f.height_diff = height_difference_text(f.card_height_cm, std::nullopt, f.lineup_height_cm);
    if (f.bust_grade.empty()) f.bust_grade = "no target";
  }
  stage.note = "lineup from the cards; height differences are shown and neither side is edited";
  return stage;
}

LineupStage copy_station(LineupStage stage, double station) {
  for (LineupFigure& f : stage.figures) f.station = station;
  stage.note = "station " + fmt(station, 3) + " of height copied to the lineup; size is not copied";
  return stage;
}

NeighbourGhost neighbour_ghost(const std::string& id, std::optional<double> neighbour_cm,
                               std::optional<double> current_cm) {
  NeighbourGhost g;
  g.id = id;
  g.height_cm = neighbour_cm;
  g.current_height_cm = current_cm;
  if (!neighbour_cm || !current_cm) {
    g.note = "stand-next-to: a card height is missing";
    return g;
  }
  // Eye line at 0.93 of stature when no eye mark exists: report the stature delta, not a guessed eye.
  g.note = "stand-next-to " + id + ": neighbour " + fmt(*neighbour_cm, 0) + " cm, current " +
           fmt(*current_cm, 0) + " cm (" + fmt(*neighbour_cm - *current_cm, 1) +
           " cm). Eye marks are missing, so only crown and stature ticks are shown.";
  return g;
}

DriftChart onion_drift(const std::vector<VersionSample>& versions) {
  DriftChart chart;
  std::string form;
  for (const VersionSample& v : versions) {
    chart.labels.push_back(v.id);
    chart.waist.push_back(v.waist_pct_h);
    const std::string f = v.form.empty() ? "base" : v.form;
    if (form.empty()) form = f;
    else if (f != form) chart.banner = "drift is computed only within one form";
  }
  if (versions.empty()) chart.banner = "no versions to onion-skin";
  return chart;
}

std::vector<FormRow> forms_strip(const std::vector<FormRow>& forms) {
  std::vector<FormRow> out = forms;
  for (FormRow& row : out) {
    if (!row.height_cm) row.note = row.form + ": card height TBD";
    else row.note = row.form + ": " + fmt(*row.height_cm, 0) + " cm; forms are not ranked";
  }
  if (out.empty()) out.push_back({"base", std::nullopt, "no other form on the card"});
  return out;
}

std::vector<AngleBand> angle_strip(const std::vector<AngleBand>& angles) {
  std::vector<AngleBand> out = angles;
  for (AngleBand& a : out) {
    if (!a.bust && !a.waist && !a.hips) a.note = a.angle + ": band marks missing";
    else a.note = a.angle + ": shared band guides";
  }
  return out;
}

GaugeReading station_gauge(Band band, const std::string& tick, std::optional<double> envelope_pct_h,
                           std::optional<double> body_pct_h) {
  GaugeReading g;
  g.band = band_name(band);
  g.tick = tick.empty() ? "no target" : tick;
  g.envelope_pct_h = envelope_pct_h;
  g.body_pct_h = body_pct_h;
  if (!envelope_pct_h) g.note = g.band + ": envelope not measured";
  else g.note = g.band + " gauge: tick " + g.tick + ", envelope " + fmt(*envelope_pct_h, 2) + " %H";
  if (body_pct_h) g.note += ", body " + fmt(*body_pct_h, 2) + " %H";
  return g;
}

LoopReading section_loop(Band band, std::optional<double> width, std::optional<double> depth,
                         std::optional<double> perimeter, bool from_mesh) {
  LoopReading loop;
  loop.band = band_name(band);
  loop.width = width;
  loop.depth = depth;
  loop.perimeter = perimeter;
  loop.estimated_ellipse = !from_mesh;
  if (!width) {
    loop.note = loop.band + ": width missing";
  } else if (!depth) {
    loop.note = loop.band + ": depth missing; no ellipse";
  } else if (from_mesh) {
    loop.note = loop.band + " loop: width " + fmt(*width, 3) + ", depth " + fmt(*depth, 3);
    if (perimeter) loop.note += ", perimeter " + fmt(*perimeter, 3);
    else loop.note += ", perimeter missing";
  } else {
    loop.note = loop.band + " estimated ellipse from front width and side depth";
  }
  return loop;
}

StatureReading stature_ruler(const StatureChain& chain) {
  StatureReading r;
  if (chain.crown && chain.ankle) r.pixel_height = std::abs(*chain.crown - *chain.ankle);
  else if (chain.crown) r.note = "stature ruler: ankle mark is missing";
  else r.note = "stature ruler: crown mark is missing";
  if (!chain.neck) {
    if (!r.note.empty()) r.note += "; ";
    r.note += "neck mark is missing";
  }
  if (!chain.knee) {
    if (!r.note.empty()) r.note += "; ";
    r.note += "knee mark is missing";
  }
  if (chain.crown && chain.neck && chain.waist && chain.hip && chain.knee && chain.ankle) {
    const double sum = std::abs(*chain.crown - *chain.neck) + std::abs(*chain.neck - *chain.waist) +
                       std::abs(*chain.waist - *chain.hip) + std::abs(*chain.hip - *chain.knee) +
                       std::abs(*chain.knee - *chain.ankle);
    const double heel = chain.heel_offset.value_or(0);
    r.chain_minus_heel = sum - heel;
    r.note = "joint-chain stature " + fmt(*r.chain_minus_heel, 1);
    if (r.pixel_height) r.note += " beside raw " + fmt(*r.pixel_height, 1);
    if (!chain.heel_offset) r.note += "; no stored heel offset";
  }
  return r;
}

ClothingAllowance clothing_allowance(std::optional<double> body, std::optional<double> envelope,
                                     bool segmentation_present) {
  ClothingAllowance c;
  c.body = body;
  c.envelope = envelope;
  if (!segmentation_present) {
    c.single_outline = true;
    c.note = "single outline: clothing allowance needs a body layer or part cuts";
    return c;
  }
  if (!body || !envelope) {
    c.note = "clothing allowance: body or envelope span is missing";
    return c;
  }
  c.allowance = *envelope - *body;
  c.note = "clothing allowance " + fmt(*c.allowance, 3) + " (envelope minus body)";
  return c;
}

CardDiff proposal_card_diff(const std::string& id, const FigureProfile& before,
                            const FigureProfile& after) {
  CardDiff d;
  d.id = id;
  d.wrote_card = false;
  auto add = [&](const std::string& field, double a, double b) {
    if (std::abs(a - b) < 1e-9) return;
    d.fields.push_back({field, fmt(a, 4), fmt(b, 4)});
  };
  add("height_scale", before.height_scale, after.height_scale);
  for (Band b : kBands) {
    add(std::string(band_name(b)) + ".width", before.band(b).width, after.band(b).width);
    add(std::string(band_name(b)) + ".depth", before.band(b).depth, after.band(b).depth);
  }
  d.note = "card diff for review; the card is not written";
  return d;
}

}  // namespace rp::dashboard::figure_lab
