#include "screens/figure_lab/core/figure_profile.hpp"

#include <algorithm>
#include <cmath>

namespace rp::dashboard::figure_lab {

const char* band_name(Band band) {
  switch (band) {
    case Band::Bust: return "bust";
    case Band::Waist: return "waist";
    case Band::Hips: return "hips";
  }
  return "?";
}

const char* confidence_name(Confidence c) {
  switch (c) {
    case Confidence::Good: return "good";
    case Confidence::Low: return "low";
    case Confidence::Unreliable: return "unreliable";
  }
  return "?";
}

const char* scale_basis_name(ScaleBasis s) {
  switch (s) {
    case ScaleBasis::None: return "none";
    case ScaleBasis::CardHeight: return "card_height";
    case ScaleBasis::ModelMetres: return "model_metres";
  }
  return "?";
}

bool FigureProfile::is_identity() const {
  if (height_scale != 1.0) return false;
  return std::all_of(bands.begin(), bands.end(),
                     [](const BandScale& s) { return s.width == 1.0 && s.depth == 1.0; });
}

BandScale scale_at(const FigureProfile& profile, double t) {
  const double f = profile.falloff > 1e-6 ? profile.falloff : 1e-6;
  double weight_sum = 0, width_sum = 0, depth_sum = 0;
  for (Band b : kBands) {
    const double d = std::abs(t - profile.band_at[static_cast<int>(b)]) / f;
    if (d >= 1.0) continue;
    const double bump = (1.0 - d * d) * (1.0 - d * d);
    const BandScale& s = profile.band(b);
    weight_sum += bump;
    width_sum += bump * (s.width - 1.0);
    depth_sum += bump * (s.depth - 1.0);
  }
  // Below a total weight of 1 the bumps fade toward 1.0; above it they are averaged, so
  // overlapping bands never add up past the strongest one.
  const double norm = std::max(1.0, weight_sum);
  return BandScale{1.0 + width_sum / norm, 1.0 + depth_sum / norm};
}

Point3 apply(const FigureProfile& profile, double height, Point3 p) {
  if (height <= 0) return p;
  const BandScale s = scale_at(profile, p.y / height);
  return Point3{p.x * s.width, p.y * profile.height_scale, p.z * s.depth};
}

namespace {
double frame_height(const ImageFrame& frame) { return frame.floor_y - frame.crown_y; }
double frame_factor(const FigureProfile& profile, const ImageFrame& frame, double y, bool side) {
  const double h = frame_height(frame);
  if (h <= 0) return 1.0;
  const BandScale s = scale_at(profile, (frame.floor_y - y) / h);
  return side ? s.depth : s.width;
}
}  // namespace

Point2 apply_image(const FigureProfile& profile, const ImageFrame& frame, Point2 p, bool side) {
  const double k = frame_factor(profile, frame, p.y, side);
  return Point2{frame.centre_x + (p.x - frame.centre_x) * k,
                frame.floor_y - (frame.floor_y - p.y) * profile.height_scale};
}

Point2 unapply_image(const FigureProfile& profile, const ImageFrame& frame, Point2 dest,
                     bool side) {
  const double hs = profile.height_scale > 1e-6 ? profile.height_scale : 1e-6;
  const double src_y = frame.floor_y - (frame.floor_y - dest.y) / hs;
  const double k = frame_factor(profile, frame, src_y, side);
  const double safe_k = std::abs(k) > 1e-6 ? k : 1e-6;
  return Point2{frame.centre_x + (dest.x - frame.centre_x) / safe_k, src_y};
}

std::optional<double> cm_per_unit(double crown_to_floor_units, const CardTargets& targets) {
  if (!targets.height_cm || *targets.height_cm <= 0 || crown_to_floor_units <= 0) {
    return std::nullopt;
  }
  return *targets.height_cm / crown_to_floor_units;
}

FigureProfile with_landmarks(FigureProfile profile, std::optional<double> bust_at,
                             std::optional<double> waist_at, std::optional<double> hips_at) {
  auto& at = profile.band_at;
  if (bust_at) at[0] = *bust_at;
  if (waist_at) at[1] = *waist_at;
  if (hips_at) at[2] = *hips_at;
  constexpr double kGap = 0.02;
  at[2] = std::clamp(at[2], 0.05, 0.98 - 2 * kGap);
  at[1] = std::clamp(at[1], at[2] + kGap, 0.98 - kGap);
  at[0] = std::clamp(at[0], at[1] + kGap, 0.98);
  return profile;
}

}  // namespace rp::dashboard::figure_lab
