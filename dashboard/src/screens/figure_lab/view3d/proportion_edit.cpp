#include "screens/figure_lab/view3d/proportion_edit.hpp"

#include <algorithm>
#include <cmath>

namespace rp::dashboard::figure_lab {
namespace {
constexpr Station cuts[] = {Station::Bust, Station::Waist, Station::Hips};
}

bool ProportionEdit::valid() const {
  if (!(std::isfinite(span) && span > 0 && std::isfinite(sole) && sole >= 0 &&
        std::isfinite(origin.x) && std::isfinite(origin.y) && std::isfinite(origin.z) &&
        std::isfinite(torso_radius) && torso_radius >= 0 &&
        profile.height_scale > 0 && std::isfinite(profile.height_scale) &&
        profile.falloff > 0 && std::isfinite(profile.falloff))) return false;
  double previous = 1.;
  for (int i = 0; i < 3; ++i) {
    const auto& scale = profile.bands[i];
    const double at = profile.band_at[i];
    if (!(scale.width > 0 && scale.depth > 0 && std::isfinite(scale.width) &&
          std::isfinite(scale.depth) && at > 0 && at < previous)) return false;
    previous = at;
  }
  return true;
}

BandScale ProportionEdit::local_scale(double x, double y) const {
  const auto band = scale_at(profile, std::clamp((y - sole) / span, 0., 1.));
  // Fade an isolated torso section out before it pulls the hanging arms
  // and lateral props with it. Keep the centre at full strength.
  if (torso_radius == 0 || std::abs(x) <= torso_radius) return band;
  const double u = std::min(1., (std::abs(x) / torso_radius - 1.) * 4.);
  const double weight = 1. - u * u * (3. - 2. * u);
  return {1. + (band.width - 1.) * weight, 1. + (band.depth - 1.) * weight};
}

Point3 ProportionEdit::figure_point(Point3 p) const {
  // Translate headwear with the crown. Do not stretch it or the sole lift.
  const double y = std::clamp(p.y - sole, 0., span);
  const auto band = local_scale(p.x, p.y);
  return {p.x * band.width, p.y + (profile.height_scale - 1.) * y, p.z * band.depth};
}

Point3 ProportionEdit::world_point(Point3 p) const {
  const auto q = figure_point({p.x - origin.x, p.y - origin.y, p.z - origin.z});
  return {q.x + origin.x, q.y + origin.y, q.z + origin.z};
}

ProportionEdit edit_frame(const FigureMesh& source, const Anatomy& ruler, const AnatomyMarks& marks) {
  ProportionEdit frame;
  frame.origin = source.origin;
  if (source.empty() || source.truncated || ruler.mm_per_unit <= 0 || ruler.stature <= 0) return frame;
  frame.span = ruler.stature / ruler.mm_per_unit;
  frame.sole = marks.heel / ruler.mm_per_unit;
  for (int i = 0; i < 3; ++i) {
    const auto& row = ruler.at(cuts[i]);
    if (row.mm) frame.profile.band_at[i] = *row.mm / ruler.stature;
    if (row.section && row.section->isolated)
      frame.torso_radius = std::max(frame.torso_radius, row.section->width / (2. * ruler.mm_per_unit));
  }
  return frame;
}

Anatomy preview_report(const FigureMesh& preview, const Anatomy& original, const ProportionEdit& edit) {
  if (!edit.valid() || preview.truncated || preview.empty() || original.mm_per_unit <= 0) return {};
  Anatomy out = original;
  out.stature *= edit.profile.height_scale;
  for (int i = 0; i < kStations; ++i) {
    auto& row = out.readings[i];
    if (row.mm) *row.mm *= edit.profile.height_scale;
    for (int band = 0; band < 3; ++band) {
      if (cuts[band] != Station(i)) continue;
      const double proposed = out.stature * edit.profile.band_at[band];
      if (!row.mm || std::abs(*row.mm - proposed) > 0.5) row.placed = false;
      row.mm = proposed;
    }
    if (!row.mm || !has_section(Station(i))) continue;
    const auto slice = intersect_plane(preview, edit.sole + *row.mm / out.mm_per_unit);
    row.section = central_contour(slice, out.mm_per_unit, row.note);
    if (row.section && row.section->width > out.stature * 0.32) {
      row.section.reset();
      row.note = "Possible arm collision";
    }
  }
  return out;
}

}  // namespace rp::dashboard::figure_lab
