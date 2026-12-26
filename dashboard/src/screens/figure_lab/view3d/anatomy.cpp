#include "screens/figure_lab/view3d/anatomy.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace rp::dashboard::figure_lab {
const char* station_name(Station s) {
  constexpr const char* names[]{"Crown", "Eyes", "Chin", "Shoulders", "Bust", "Underbust",
                                "Waist", "Hips", "Inseam", "Knee", "Ankle", "Floor"};
  return names[static_cast<int>(s)];
}

bool has_section(Station s) { return s >= Station::Shoulder && s <= Station::Hips; }

namespace {
using S = Station;

// Search only inside a bounded anatomical window. The extremum is a candidate,
// never an asserted landmark. Refine the winning neighbourhood at 1 mm.
StationReading estimate(const FigureMesh& mesh, const Anatomy& ruler, int heel, S s,
                        double low, double high) {
  const int begin = static_cast<int>(std::ceil(low * ruler.stature));
  const int end = static_cast<int>(std::floor(high * ruler.stature));
  const int middle = (begin + end) / 2;
  StationReading best;
  best.note = "No reliable section · place a station";
  double score = -std::numeric_limits<double>::infinity();
  const auto consider = [&](int mm) {
    std::string note;
    const auto slice = intersect_plane(mesh, (heel + mm) / ruler.mm_per_unit);
    auto cut = central_contour(slice, ruler.mm_per_unit, note);
    if (!cut || cut->width > ruler.stature * 0.32) {
      if (!best.mm && !slice.empty()) best.note = cut ? "Possible arm collision" : note;
      return;
    }
    const double value = s == S::Bust ? cut->depth : s == S::Waist ? -cut->width :
                         s == S::Underbust ? -cut->circumference : cut->width;
    if (value > score + 1e-5 || (std::abs(value - score) <= 1e-5 &&
                                 best.mm && std::abs(mm - middle) < std::abs(*best.mm - middle))) {
      best = {double(mm), cut, false, std::move(note)};
      score = value;
    }
  };
  constexpr int step = 10;
  for (int mm = begin; mm <= end; mm += step) consider(mm);
  if (best.mm) {
    const int centre = static_cast<int>(*best.mm);
    for (int mm = std::max(begin, centre - step + 1); mm <= std::min(end, centre + step - 1); ++mm)
      if (mm != centre) consider(mm);
  }
  return best;
}
}  // namespace

Anatomy measure_anatomy(const FigureMesh& mesh, const CardTargets& targets,
                        const AnatomyMarks& marks) {
  Anatomy out;
  if (mesh.truncated || mesh.empty() || !std::isfinite(mesh.height)) {
    out.warning = mesh.truncated ? "Truncated mesh · readings withheld" : "No usable mesh";
    return out;
  }
  if (marks.headwear < 0 || marks.heel < 0) {
    out.warning = "Invalid exclusion planes";
    return out;
  }
  const auto scale = choose_scale(mesh.height, targets);
  out.basis = marks.file_metres ? ScaleBasis::ModelMetres : scale.basis;
  if (out.basis == ScaleBasis::None) {
    out.warning = "No scale · check file units or card height";
    return out;
  }

  // A normalised file has no independent height. The known card length
  // spans the unmasked body. Never force a metric mesh back to the card.
  const double excluded = double(marks.headwear) + marks.heel;
  const double total = out.basis == ScaleBasis::ModelMetres ? mesh.height * 1000. :
                       *scale.card_height_cm * 10. + excluded;
  out.stature = total - excluded;
  if (!std::isfinite(total) || out.stature < 1 || total > 20000 ||
      !std::isfinite(total / mesh.height)) {
    out.warning = "Check file scale and exclusion planes";
    out.basis = ScaleBasis::None;
    out.stature = 0;
    return out;
  }
  out.mm_per_unit = total / mesh.height;
  if (!marks.confirmed) out.warning = "Provisional scale · check headwear and heels";
  auto& rows = out.readings;
  const auto row = [&](S s) -> StationReading& { return rows[static_cast<int>(s)]; };
  if (marks.confirmed) {
    row(S::Crown) = {out.stature, {}, true, "Headwear excluded"};
    row(S::Floor) = {0., {}, true, "Heel offset excluded"};
  } else {
    row(S::Crown).note = row(S::Floor).note = "Confirm bounds first";
  }

  for (int i = 1; i < kStations - 1; ++i) {
    const auto s = static_cast<S>(i);
    auto& r = rows[i];
    if (!marks.height[i]) {
      r.note = "Place on the model";
      continue;
    }
    const int mm = *marks.height[i];
    if (mm <= 0 || mm >= out.stature) {
      r.note = "Outside the unmasked body";
      continue;
    }
    const auto slice = intersect_plane(mesh, (double(marks.heel) + mm) / out.mm_per_unit);
    if (slice.empty()) {
      r.note = "No geometry at this line";
      continue;
    }
    r.mm = mm;
    r.placed = true;
    if (has_section(s)) {
      r.section = central_contour(slice, out.mm_per_unit, r.note);
      if (r.section && r.section->width > out.stature * 0.32) {
        r.section.reset();
        r.note = "Excess span · possible arm collision";
      }
    }
  }
  const auto derive = [&](S s, double lo, double hi) {
    if (!marks.height[static_cast<int>(s)]) row(s) = estimate(mesh, out, marks.heel, s, lo, hi);
  };
  derive(S::Shoulder, 0.775, 0.842);
  derive(S::Bust, 0.68, 0.77);
  derive(S::Waist, 0.56, 0.64);
  derive(S::Hips, 0.465, 0.555);
  if (row(S::Waist).mm && row(S::Bust).mm)
    derive(S::Underbust, *row(S::Waist).mm / out.stature + 0.015,
           *row(S::Bust).mm / out.stature - 0.012);

  // A crossed manual mark invalidates the conflicting lines instead of
  // silently sorting them into a different anatomical meaning.
  std::array<bool, kStations> crossed{};
  for (int i = 1; i < kStations - 1; ++i) {
    if (!rows[i].mm) continue;
    for (int j = i + 1; j < kStations - 1; ++j) {
      if (!rows[j].mm || *rows[i].mm > *rows[j].mm) continue;
      if (rows[i].placed == rows[j].placed) crossed[i] = crossed[j] = true;
      else crossed[rows[i].placed ? j : i] = true;
    }
  }
  for (int i = 1; i < kStations - 1; ++i)
    if (crossed[i]) rows[i] = {{}, {}, false, "Station order conflict · check marks"};
  return out;
}

std::optional<double> dimension(const StationReading& row, Dimension kind) {
  if (kind == Dimension::Height) return row.mm;
  if (!row.section) return {};
  if (kind == Dimension::Width) return row.section->width;
  if (kind == Dimension::Depth) return row.section->depth;
  return row.section->circumference;
}

std::optional<int> difference_mm(const StationReading& row, const StationReading& reference,
                                  Dimension kind) {
  const auto a = dimension(row, kind), b = dimension(reference, kind);
  if (!a || !b) return {};
  return static_cast<int>(std::lround(*a - *b));
}
}  // namespace rp::dashboard::figure_lab
