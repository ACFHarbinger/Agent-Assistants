#include "screens/figure_lab/canvas2d/canvas2d_model.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>

namespace rp::dashboard::figure_lab {

namespace {

// Fixed-point text in the classic locale, so a reading reads "30.9" whatever LC_NUMERIC the
// process runs under (QApplication adopts the user's locale).
std::string fixed(double value, int decimals) {
  std::ostringstream out;
  out.imbue(std::locale::classic());
  out << std::fixed << std::setprecision(decimals) << value;
  return out.str();
}

int band_index(Band b) { return static_cast<int>(b); }

}  // namespace

bool CanvasLandmarks::is_placed(const std::string& name) const {
  return std::find(placed.begin(), placed.end(), name) != placed.end();
}

void CanvasLandmarks::mark_placed(const std::string& name) {
  if (!is_placed(name)) placed.push_back(name);
}

CanvasLandmarks default_landmarks(int image_width, int image_height,
                                  const FigureProfile& profile) {
  CanvasLandmarks lm;
  const double w = std::max(1, image_width);
  const double h = std::max(1, image_height);
  lm.frame.centre_x = w / 2.0;
  lm.frame.crown_y = 0.04 * h;
  lm.frame.floor_y = 0.96 * h;
  lm.bands = profile.band_at;
  return lm;
}

double band_row(const ImageFrame& frame, double fraction) {
  return frame.floor_y - fraction * (frame.floor_y - frame.crown_y);
}

double band_fraction_at_row(const ImageFrame& frame, double row) {
  const double h = frame.floor_y - frame.crown_y;
  if (std::abs(h) < 1e-9) return 0.0;
  return (frame.floor_y - row) / h;
}

void set_band_row(CanvasLandmarks& landmarks, Band band, double row) {
  FigureProfile p;
  p.band_at = landmarks.bands;
  const double f = band_fraction_at_row(landmarks.frame, row);
  std::optional<double> at[3];
  at[band_index(band)] = f;
  p = with_landmarks(p, at[0], at[1], at[2]);
  landmarks.bands = p.band_at;
}

// std::min/std::max rather than std::clamp: the bounds can cross when a stored frame lies
// outside the image range, and std::clamp with lo > hi is undefined.
double dragged_crown_row(double row, double floor_y, double image_height, double min_frame) {
  return std::min(std::max(row, -image_height), floor_y - min_frame);
}

double dragged_floor_row(double row, double crown_y, double image_height, double min_frame) {
  return std::max(std::min(row, 2 * image_height), crown_y + min_frame);
}

FigureProfile effective_profile(const FigureProfile& profile, const CanvasLandmarks& landmarks) {
  std::optional<double> at[3];
  for (Band b : kBands) {
    if (landmarks.band_placed(b)) at[band_index(b)] = landmarks.bands[band_index(b)];
  }
  return with_landmarks(profile, at[0], at[1], at[2]);
}

RulerScale ruler_scale(const CanvasLandmarks& landmarks, const CardTargets& targets) {
  RulerScale r;
  const bool crown = landmarks.is_placed(kPlacedCrown);
  const bool floor = landmarks.is_placed(kPlacedFloor);
  if (!crown || !floor) {
    r.reason = !crown && !floor ? "no scale: crown and floor lines not placed"
               : !crown         ? "no scale: crown line not placed"
                                : "no scale: floor line not placed";
    return r;
  }
  if (!targets.height_cm || *targets.height_cm <= 0) {
    r.reason = "no scale: the card has no height_cm";
    return r;
  }
  const auto cm = cm_per_unit(landmarks.frame.floor_y - landmarks.frame.crown_y, targets);
  if (!cm) {
    r.reason = "no scale: the floor line is not below the crown line";
    return r;
  }
  r.cm_per_px = cm;
  r.basis = ScaleBasis::CardHeight;
  return r;
}

void FrozenRuler::begin(const RulerScale& current) {
  if (!frozen_) frozen_ = current;
}

void FrozenRuler::end() { frozen_.reset(); }

std::string band_target(const CardTargets& targets, Band band) {
  if (band == Band::Bust && !targets.bust_grade.empty()) return targets.bust_grade;
  return "no target";
}

BandReading read_band(const CanvasLandmarks& landmarks, const BandEdges& edges, Band band,
                      const CardTargets& targets, const RulerScale& ruler, bool side) {
  BandReading r;
  r.band = band;
  r.basis = ruler.basis;
  r.target = band_target(targets, band);
  r.measurement.band = band;
  const EdgeHandles& e = edges[band_index(band)];
  if (!e.placed()) {
    r.has_reading = false;
    r.measurement.confidence = Confidence::Unreliable;
    r.status = !e.left && !e.right ? "no reading: edge handles not placed"
               : !e.left           ? "no reading: left edge not placed"
                                   : "no reading: right edge not placed";
    r.measurement.reasons.push_back(r.status);
    return r;
  }
  r.has_reading = true;
  const double units = std::abs(*e.right - *e.left);
  std::optional<double> cm;
  if (ruler.cm_per_px) cm = units * *ruler.cm_per_px;
  if (side) {
    r.measurement.depth_units = units;
    r.measurement.depth_cm = cm;
  } else {
    r.measurement.width_units = units;
    r.measurement.width_cm = cm;
  }

  auto& reasons = r.measurement.reasons;
  bool unreliable = false;
  if (units < 1.0) {
    reasons.push_back("edges are less than 1 px apart");
    unreliable = true;
  }
  if (!landmarks.band_placed(band)) {
    reasons.push_back(std::string("the ") + band_name(band) + " line is the default, not placed");
  }
  if (ruler.basis == ScaleBasis::None) {
    reasons.push_back(ruler.reason.empty() ? std::string("no scale") : ruler.reason);
  }
  if (e.from_alpha) {
    reasons.push_back("edges fit from the alpha outline: an envelope (hair, arms, props count)");
    if (e.alpha_spans > 1) {
      reasons.push_back("the row has " + std::to_string(e.alpha_spans) +
                        " solid spans: arms or props may be inside");
    }
  }
  r.measurement.confidence = unreliable        ? Confidence::Unreliable
                             : reasons.empty() ? Confidence::Good
                                               : Confidence::Low;
  return r;
}

BandReading preview_band(const BandReading& before, const FigureProfile& effective, bool side) {
  BandReading r = before;
  if (!r.has_reading) return r;
  const BandScale s = scale_at(effective, effective.band_at[band_index(before.band)]);
  const double k = side ? s.depth : s.width;
  Measurement& m = r.measurement;
  m.width_units *= k;
  m.depth_units *= k;
  if (m.width_cm) *m.width_cm *= k;
  if (m.depth_cm) *m.depth_cm *= k;
  return r;
}

std::array<BandReading, 3> read_bands(const CanvasLandmarks& landmarks, const BandEdges& edges,
                                      const CardTargets& targets, const RulerScale& ruler,
                                      bool side) {
  std::array<BandReading, 3> out;
  for (Band b : kBands) out[band_index(b)] = read_band(landmarks, edges, b, targets, ruler, side);
  return out;
}

std::array<BandReading, 3> preview_bands(const std::array<BandReading, 3>& before,
                                         const FigureProfile& effective, bool side) {
  std::array<BandReading, 3> out;
  for (std::size_t i = 0; i < out.size(); ++i) out[i] = preview_band(before[i], effective, side);
  return out;
}

double reading_units(const BandReading& r) {
  return r.measurement.depth_units > 0 ? r.measurement.depth_units : r.measurement.width_units;
}

std::optional<double> reading_cm(const BandReading& r) {
  return r.measurement.depth_cm ? r.measurement.depth_cm : r.measurement.width_cm;
}

std::optional<double> band_ratio(const std::array<BandReading, 3>& readings, Band num, Band den) {
  const BandReading& a = readings[band_index(num)];
  const BandReading& b = readings[band_index(den)];
  if (!a.has_reading || !b.has_reading) return std::nullopt;
  const double d = reading_units(b);
  if (d <= 0) return std::nullopt;
  return reading_units(a) / d;
}

std::string format_reading(const BandReading& r, bool side) {
  std::string line = band_name(r.band);
  if (!r.has_reading) {
    return line + ": " + r.status + " | target: " + r.target;
  }
  line += side ? " depth " : " width ";
  line += fixed(reading_units(r), 0) + " px";
  if (const auto cm = reading_cm(r)) {
    line += " = " + fixed(*cm, 1) + " cm";
  } else {
    line += " (no cm)";
  }
  line += " | target: " + r.target;
  line += " | ";
  line += confidence_name(r.measurement.confidence);
  if (!r.measurement.reasons.empty()) {
    line += ": ";
    // The most specific reason first: a span count says more than "envelope".
    std::vector<std::string> reasons = r.measurement.reasons;
    std::stable_partition(reasons.begin(), reasons.end(), [](const std::string& s) {
      return s.find("solid spans") != std::string::npos;
    });
    for (std::size_t i = 0; i < reasons.size(); ++i) {
      if (i) line += "; ";
      line += reasons[i];
    }
  }
  return line;
}

std::optional<double> mm_per_screen_px(const std::optional<double>& cm_per_px, double zoom) {
  if (!cm_per_px || zoom <= 0) return std::nullopt;
  return *cm_per_px * 10.0 / zoom;
}

std::string pixel_budget_text(const RulerScale& ruler, double zoom) {
  const auto mm = mm_per_screen_px(ruler.cm_per_px, zoom);
  if (!mm) {
    return "1 px = ? mm (" + (ruler.reason.empty() ? std::string("no scale") : ruler.reason) + ")";
  }
  return "1 px = " + fixed(*mm, 2) + " mm at " + fixed(zoom, 2) + "x (" +
         scale_basis_name(ruler.basis) + ")";
}

}  // namespace rp::dashboard::figure_lab
