#include "screens/figure_lab/view3d/figure_measure.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>

#include "screens/figure_lab/core/honest.hpp"
#include "screens/figure_lab/view3d/figure_stations.hpp"

namespace rp::dashboard::figure_lab {

namespace {

constexpr double kMetresMin = 1.2, kMetresMax = 2.4;  // a plausible standing height in metres
constexpr double kMetresTolerance = 0.10;             // within 10 % of the card height
constexpr double kFacingLimitDeg = 15.0;              // turned further than this: low

// Fixed-point text in the classic locale, so "1.70" never becomes "1,70" when QApplication
// has set a decimal-comma LC_NUMERIC. `sign` puts a + on positive numbers.
std::string fmt(double v, int decimals, bool sign = false) {
  std::ostringstream os;
  os.imbue(std::locale::classic());
  if (sign) os << std::showpos;
  os << std::fixed << std::setprecision(decimals) << v;
  return os.str();
}

void lower(Confidence& c, Confidence to) {
  if (static_cast<int>(to) > static_cast<int>(c)) c = to;
}

}  // namespace

ScaleInfo choose_scale(double model_height_units, const CardTargets& targets) {
  ScaleInfo s;
  s.model_height_units = model_height_units;
  if (targets.height_cm && *targets.height_cm > 0) s.card_height_cm = targets.height_cm;
  if (model_height_units <= 0) {
    s.note = "the model has no height";
    return s;
  }
  if (!s.card_height_cm) {
    s.note = "the card has no height: ratios only";
    return s;
  }
  const double card_m = *s.card_height_cm / 100.0;
  const bool plausible_metres = model_height_units >= kMetresMin && model_height_units <= kMetresMax;
  if (plausible_metres && std::abs(model_height_units - card_m) <= kMetresTolerance * card_m) {
    s.basis = ScaleBasis::ModelMetres;
    s.cm_per_unit = 100.0;
    const double diff_cm = (model_height_units - card_m) * 100.0;
    s.note = "model " + fmt(model_height_units, 2) + " m, card " + fmt(*s.card_height_cm, 0) +
             " cm (" + fmt(diff_cm, 1, true) + " cm)";
    return s;
  }
  s.basis = ScaleBasis::CardHeight;
  s.cm_per_unit = cm_per_unit(model_height_units, targets);
  if (plausible_metres) {
    s.note = "model " + fmt(model_height_units, 2) + " m is more than 10 % off the card's " +
             fmt(*s.card_height_cm, 0) + " cm: scaled to the card height";
  } else {
    s.note = "crown-to-floor matched to the card's " + fmt(*s.card_height_cm, 0) + " cm";
  }
  return s;
}

std::string band_target(Band band, const CardTargets& targets) {
  if (band == Band::Bust && !targets.bust_grade.empty()) return targets.bust_grade;
  return "no target";
}

MeshBandReadings measure_bands(const FigureMesh& figure, const FigureProfile& profile,
                           const ScaleInfo& scale, const CardTargets& targets,
                           const std::array<bool, 3>& placed, double reference_height) {
  MeshBandReadings out{};
  const double ref = reference_height > 0 ? reference_height : figure.height;
  const std::optional<double> facing = figure_facing(figure, ref);
  const MeshStations derived = derive_stations(figure);
  for (Band b : kBands) {
    const int i = static_cast<int>(b);
    MeshBandReading& r = out[static_cast<std::size_t>(i)];
    r.band = b;
    r.placed = placed[static_cast<std::size_t>(i)];
    if (r.placed) {
      r.at = profile.band_at[static_cast<std::size_t>(i)];
      r.station_source = "marked";
    } else if (derived.found[static_cast<std::size_t>(i)]) {
      r.at = derived.band_at[static_cast<std::size_t>(i)];
      r.station_source = "derived";
    } else {
      r.at = profile.band_at[static_cast<std::size_t>(i)];
      r.station_source = "proxy";
    }
    r.y_units = r.at * figure.height;
    r.target = band_target(b, targets);
    Measurement& m = r.m;
    m.band = b;
    m.confidence = Confidence::Good;

    if (figure.truncated) {
      lower(m.confidence, Confidence::Unreliable);
      m.reasons.push_back("the mesh was cut short at " + std::to_string(figure.triangle_count()) +
                          " triangles");
    }
    const FigureSlice s = slice_figure(figure, r.y_units, ref);
    r.envelope_width_units = s.width();
    r.envelope_depth_units = s.depth();
    r.spans = s.spans;
    r.behind = s.behind;
    r.facing_deg = facing;
    r.perimeter_units = slice_perimeter(s);
    if (s.empty()) {
      lower(m.confidence, Confidence::Unreliable);
      m.reasons.push_back("nothing at this height");
    } else if (!s.has_body()) {
      // No part at the centre line: report the envelope, flagged.
      m.width_units = s.width();
      m.depth_units = s.depth();
      r.body_min_x = s.min_x;
      r.body_max_x = s.max_x;
      r.body_min_z = s.min_z;
      r.body_max_z = s.max_z;
      const HalfSpans hs = half_spans(s.min_x, s.max_x);
      r.half_left = hs.left;
      r.half_right = hs.right;
      lower(m.confidence, Confidence::Unreliable);
      m.reasons.push_back("no body at the centre line; the whole cut is measured");
    } else {
      m.width_units = s.body_width();
      m.depth_units = s.body_depth();
      const SlicePart& body = s.parts[static_cast<std::size_t>(s.body)];
      r.body_min_x = body.min_x;
      r.body_max_x = body.max_x;
      r.body_min_z = body.min_z;
      r.body_max_z = body.max_z;
      const HalfSpans hs = half_spans(body.min_x, body.max_x);
      r.half_left = hs.left;
      r.half_right = hs.right;
      if (s.beside > 0) {
        lower(m.confidence, Confidence::Low);
        m.reasons.push_back("arms inside the slice (" + std::to_string(s.spans) +
                            " spans); the width is the body alone");
      }
      if (s.behind > 0) {
        lower(m.confidence, Confidence::Low);
        m.reasons.push_back("hair, a cape or a prop behind or in front; the depth is the body alone");
      }
      if (facing && std::abs(*facing) > kFacingLimitDeg) {
        lower(m.confidence, Confidence::Low);
        m.reasons.push_back("the body is turned about " + fmt(std::abs(*facing), 0) +
                            " degrees from the front");
      }
    }
    if (scale.cm_per_unit) {
      m.width_cm = m.width_units * *scale.cm_per_unit;
      m.depth_cm = m.depth_units * *scale.cm_per_unit;
    } else {
      lower(m.confidence, Confidence::Low);
      m.reasons.push_back("no scale basis: ratios only");
    }
    if (!r.placed) {
      lower(m.confidence, Confidence::Low);
      m.reasons.push_back("default band height, not a placed landmark");
    }
  }
  // Plausibility: arms, hands or a coat touching the torso join the body part with no gap,
  // so the span count cannot see them. A waist that reads as wide as the bust or the hips
  // is the sign; say so rather than report a clean reading.
  MeshBandReading& waist = out[static_cast<std::size_t>(Band::Waist)];
  const double bust_w = out[static_cast<std::size_t>(Band::Bust)].m.width_units;
  const double hips_w = out[static_cast<std::size_t>(Band::Hips)].m.width_units;
  if (waist.m.width_units > 0 && bust_w > 0 && hips_w > 0 && waist.m.width_units >= std::min(bust_w, hips_w)) {
    lower(waist.m.confidence, Confidence::Low);
    waist.m.reasons.insert(waist.m.reasons.begin(),
                           "waist reads as wide as the bust or hips: arms, hands or a coat are probably "
                           "joined to the body here");
  }
  return out;
}

FigureReadings measure_figure(const FigureMesh& original, const FigureMesh& adjusted,
                              const FigureProfile& profile, const CardTargets& targets,
                              const std::array<bool, 3>& placed) {
  FigureReadings r;
  r.scale = choose_scale(original.height, targets);
  r.truncated = original.truncated;
  r.triangles = original.triangle_count();
  r.original = measure_bands(original, profile, r.scale, targets, placed, original.height);
  r.adjusted = measure_bands(adjusted, profile, r.scale, targets, placed, original.height);
  return r;
}

std::optional<double> width_ratio(const MeshBandReadings& readings, Band numerator, Band denominator) {
  const double a = readings[static_cast<std::size_t>(numerator)].m.width_units;
  const double b = readings[static_cast<std::size_t>(denominator)].m.width_units;
  if (a <= 0 || b <= 0) return std::nullopt;
  return a / b;
}

std::optional<double> mm_per_pixel(const ScaleInfo& scale, double px_per_unit) {
  if (!scale.cm_per_unit || px_per_unit <= 0) return std::nullopt;
  return *scale.cm_per_unit * 10.0 / px_per_unit;
}

}  // namespace rp::dashboard::figure_lab
