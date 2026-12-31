#include "screens/figure_lab/core/sketch_proportion.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace rp::dashboard::figure_lab {
namespace {

constexpr double kPi = 3.14159265358979323846;

std::size_t idx(SketchLandmark lm) { return static_cast<std::size_t>(lm); }

std::string fixed_str(double value, int decimals, bool show_sign) {
  std::ostringstream os;
  os.setf(std::ios::fixed);
  os << std::setprecision(decimals);
  if (show_sign) os << (value >= 0.0 ? '+' : '-');
  os << (show_sign ? std::abs(value) : value);
  return os.str();
}

}  // namespace

const char* sketch_landmark_id(SketchLandmark lm) {
  switch (lm) {
    case SketchLandmark::Crown: return "crown";
    case SketchLandmark::Chin: return "chin";
    case SketchLandmark::LeftShoulder: return "l_shoulder";
    case SketchLandmark::RightShoulder: return "r_shoulder";
    case SketchLandmark::Bust: return "bust";
    case SketchLandmark::Waist: return "waist";
    case SketchLandmark::Hip: return "hip";
    case SketchLandmark::Crotch: return "crotch";
    case SketchLandmark::Knee: return "knee";
    case SketchLandmark::Heel: return "heel";
  }
  return "?";
}

const char* sketch_landmark_label(SketchLandmark lm) {
  switch (lm) {
    case SketchLandmark::Crown: return "Crown";
    case SketchLandmark::Chin: return "Chin";
    case SketchLandmark::LeftShoulder: return "L Shoulder";
    case SketchLandmark::RightShoulder: return "R Shoulder";
    case SketchLandmark::Bust: return "Bust";
    case SketchLandmark::Waist: return "Waist";
    case SketchLandmark::Hip: return "Hip";
    case SketchLandmark::Crotch: return "Crotch";
    case SketchLandmark::Knee: return "Knee";
    case SketchLandmark::Heel: return "Heel";
  }
  return "?";
}

bool sketch_landmark_supports_span(SketchLandmark lm) {
  return lm == SketchLandmark::Bust || lm == SketchLandmark::Waist || lm == SketchLandmark::Hip;
}

bool SketchMark::has_span() const {
  return placed && span_left_x.has_value() && span_right_x.has_value() &&
         std::abs(*span_right_x - *span_left_x) > 1e-6;
}

double SketchMark::span_width_px() const {
  if (!has_span()) return 0.0;
  return std::abs(*span_right_x - *span_left_x);
}

std::string format_signed_pct_h(double delta) {
  return fixed_str(delta, 1, true) + " %H";
}

std::string format_signed_ratio(double delta) {
  return fixed_str(delta, 2, true) + "x";
}

CardProportionTargets card_proportion_targets(const CardTargets& card,
                                                std::optional<double> card_head_heights) {
  CardProportionTargets out;

  // Head-to-body ratio: explicit card `head_heights` takes precedence over `height_class`.
  if (card_head_heights && *card_head_heights >= 4.0 && *card_head_heights <= 10.0) {
    out.head_heights = *card_head_heights;
    out.head_source = "card head_heights (" + fixed_str(*card_head_heights, 2, false) + ")";
  } else if (card.height_class == "short") {
    out.head_heights = 7.0;
    out.head_source = "height_class=short (7.00)";
  } else if (card.height_class == "average") {
    out.head_heights = 7.5;
    out.head_source = "height_class=average (7.50)";
  } else if (card.height_class == "tall") {
    out.head_heights = 7.75;
    out.head_source = "height_class=tall (7.75)";
  } else if (card.height_class == "statuesque") {
    out.head_heights = 8.0;
    out.head_source = "height_class=statuesque (8.00)";
  } else if (card.height_class == "non-human") {
    out.head_source = "no target (non-human)";
  } else {
    out.head_source = "no target";
  }

  if (out.head_heights) {
    const double hh = 100.0 / *out.head_heights;
    out.head_height_pct = hh;
    out.chin_pct = 100.0 - hh;
    out.shoulder_pct = 100.0 - 1.38 * hh;

    if (card.height_class == "short") {
      out.crotch_pct = 47.5;
      out.knee_pct = 26.0;
    } else if (card.height_class == "tall") {
      out.crotch_pct = 48.5;
      out.knee_pct = 27.0;
    } else if (card.height_class == "statuesque") {
      out.crotch_pct = 50.0;
      out.knee_pct = 28.0;
    } else {
      out.crotch_pct = 48.0;
      out.knee_pct = 26.5;
    }
    const double torso = *out.chin_pct - *out.crotch_pct;
    if (torso > 0.0) out.leg_to_torso_ratio = *out.crotch_pct / torso;
  }

  // Horizontal front-view width targets (%H) by card `build`.
  if (card.build == "petite") {
    out.shoulder_width_pct = 20.5;
    out.waist_width_pct = 13.5;
    out.hip_width_pct = 19.0;
    out.build_source = "build=petite";
  } else if (card.build == "slim") {
    out.shoulder_width_pct = 21.5;
    out.waist_width_pct = 13.8;
    out.hip_width_pct = 19.5;
    out.build_source = "build=slim";
  } else if (card.build == "athletic") {
    out.shoulder_width_pct = 23.5;
    out.waist_width_pct = 15.0;
    out.hip_width_pct = 20.5;
    out.build_source = "build=athletic";
  } else if (card.build == "curvy") {
    out.shoulder_width_pct = 22.0;
    out.waist_width_pct = 14.5;
    out.hip_width_pct = 22.5;
    out.build_source = "build=curvy";
  } else if (card.build == "voluptuous") {
    out.shoulder_width_pct = 23.0;
    out.waist_width_pct = 15.5;
    out.hip_width_pct = 24.0;
    out.build_source = "build=voluptuous";
  } else if (card.build == "muscular") {
    out.shoulder_width_pct = 25.5;
    out.waist_width_pct = 16.5;
    out.hip_width_pct = 21.5;
    out.build_source = "build=muscular";
  } else if (card.build == "stocky") {
    out.shoulder_width_pct = 24.5;
    out.waist_width_pct = 17.5;
    out.hip_width_pct = 22.5;
    out.build_source = "build=stocky";
  } else if (card.build == "non-human") {
    out.build_source = "no target (non-human)";
  } else {
    out.build_source = "no target";
  }

  if (out.waist_width_pct && out.hip_width_pct && *out.hip_width_pct > 0.0) {
    out.waist_to_hip_ratio = *out.waist_width_pct / *out.hip_width_pct;
  }
  if (out.shoulder_width_pct && out.hip_width_pct && *out.hip_width_pct > 0.0) {
    out.shoulder_to_hip_ratio = *out.shoulder_width_pct / *out.hip_width_pct;
  }

  if (card.bust_grade == "small") {
    out.bust_width_pct = 17.5;
    out.bust_source = "bust=small";
  } else if (card.bust_grade == "medium") {
    out.bust_width_pct = 18.8;
    out.bust_source = "bust=medium";
  } else if (card.bust_grade == "large") {
    out.bust_width_pct = 20.2;
    out.bust_source = "bust=large";
  } else if (card.bust_grade == "very-large") {
    out.bust_width_pct = 21.5;
    out.bust_source = "bust=very-large";
  } else if (card.bust_grade == "huge") {
    out.bust_width_pct = 22.8;
    out.bust_source = "bust=huge";
  } else {
    out.bust_source = "no target";
  }

  return out;
}

void SketchProportionModel::push_undo() {
  undo_stack_.push_back(marks_);
  if (undo_stack_.size() > 128) undo_stack_.erase(undo_stack_.begin());
}

void SketchProportionModel::place_landmark(SketchLandmark lm, double x, double y) {
  push_undo();
  SketchMark& m = marks_[idx(lm)];
  m.x = x;
  m.y = y;
  m.placed = true;
}

void SketchProportionModel::place_band_with_span(SketchLandmark lm, double center_x, double y,
                                                 double left_x, double right_x) {
  push_undo();
  SketchMark& m = marks_[idx(lm)];
  m.x = center_x;
  m.y = y;
  m.placed = true;
  if (sketch_landmark_supports_span(lm)) {
    m.span_left_x = std::min(left_x, right_x);
    m.span_right_x = std::max(left_x, right_x);
  }
}

void SketchProportionModel::set_band_span(SketchLandmark lm, double left_x, double right_x) {
  if (!sketch_landmark_supports_span(lm)) return;
  push_undo();
  SketchMark& m = marks_[idx(lm)];
  m.placed = true;
  m.span_left_x = std::min(left_x, right_x);
  m.span_right_x = std::max(left_x, right_x);
  m.x = 0.5 * (*m.span_left_x + *m.span_right_x);
}

void SketchProportionModel::clear_landmark(SketchLandmark lm) {
  if (!marks_[idx(lm)].placed) return;
  push_undo();
  marks_[idx(lm)] = SketchMark{};
}

void SketchProportionModel::clear_all() {
  if (placed_count() == 0) return;
  push_undo();
  marks_ = {};
}

bool SketchProportionModel::undo() {
  if (undo_stack_.empty()) return false;
  marks_ = undo_stack_.back();
  undo_stack_.pop_back();
  return true;
}

const SketchMark& SketchProportionModel::mark(SketchLandmark lm) const { return marks_[idx(lm)]; }

int SketchProportionModel::placed_count() const {
  int n = 0;
  for (const SketchMark& m : marks_) {
    if (m.placed) ++n;
  }
  return n;
}

std::optional<SketchLandmark> SketchProportionModel::next_unplaced() const {
  for (SketchLandmark lm : kSketchLandmarks) {
    if (!marks_[idx(lm)].placed) return lm;
  }
  return std::nullopt;
}

SketchProportionReport SketchProportionModel::evaluate(
    const CardTargets& card, std::optional<double> card_head_heights) const {
  SketchProportionReport r;
  r.placed_count = placed_count();
  const CardProportionTargets targets = card_proportion_targets(card, card_head_heights);
  r.target_head_units = targets.head_heights;

  const SketchMark& crown = mark(SketchLandmark::Crown);
  const SketchMark& chin = mark(SketchLandmark::Chin);
  const SketchMark& ls = mark(SketchLandmark::LeftShoulder);
  const SketchMark& rs = mark(SketchLandmark::RightShoulder);
  const SketchMark& bust = mark(SketchLandmark::Bust);
  const SketchMark& waist = mark(SketchLandmark::Waist);
  const SketchMark& hip = mark(SketchLandmark::Hip);
  const SketchMark& crotch = mark(SketchLandmark::Crotch);
  const SketchMark& knee = mark(SketchLandmark::Knee);
  const SketchMark& heel = mark(SketchLandmark::Heel);

  if (crown.placed && heel.placed && heel.y > crown.y) {
    r.has_stature = true;
    r.stature_px = heel.y - crown.y;
    if (card.height_cm && *card.height_cm > 0.0) {
      r.cm_per_px = *card.height_cm / r.stature_px;
    }
  }

  auto pct_from_heel = [&](double y) -> std::optional<double> {
    if (!r.has_stature) return std::nullopt;
    return 100.0 * (heel.y - y) / r.stature_px;
  };
  auto pct_span = [&](double px) -> std::optional<double> {
    if (!r.has_stature) return std::nullopt;
    return 100.0 * px / r.stature_px;
  };
  auto to_cm = [&](const std::optional<double>& pct) -> std::optional<double> {
    if (!pct || !card.height_cm || *card.height_cm <= 0.0) return std::nullopt;
    return (*pct / 100.0) * *card.height_cm;
  };

  auto add_row = [&](std::string key, std::string label, std::string kind, std::string unit,
                     std::optional<double> measured, std::optional<double> target,
                     std::string target_note, std::string status_note) {
    ProportionDeltaRow row;
    row.key = std::move(key);
    row.label = std::move(label);
    row.kind = std::move(kind);
    row.unit = unit;
    row.measured = measured;
    if (unit == "%H") row.measured_cm = to_cm(measured);
    row.target = target;
    if (measured && target) row.delta = *measured - *target;
    row.target_note = std::move(target_note);
    row.status_note = std::move(status_note);
    r.rows.push_back(std::move(row));
  };

  const std::string stature_missing =
      !crown.placed && !heel.placed ? "missing Crown, Heel"
      : !crown.placed               ? "missing Crown"
      : !heel.placed                ? "missing Heel"
      : (heel.y <= crown.y ? "Heel must sit below Crown" : "");

  // 1. Head height (%H) + head-to-body ratio.
  std::optional<double> head_pct;
  std::string head_status = stature_missing;
  if (r.has_stature && chin.placed && chin.y > crown.y) {
    const double head_px = chin.y - crown.y;
    head_pct = pct_span(head_px);
    r.measured_head_units = r.stature_px / head_px;
    if (r.target_head_units) {
      r.head_units_delta = *r.measured_head_units - *r.target_head_units;
    }
  } else if (head_status.empty()) {
    head_status = !chin.placed ? "missing Chin" : "Chin must sit below Crown";
  }
  add_row("head_height", "Head height (Crown-Chin)", "height", "%H", head_pct,
          targets.head_height_pct, targets.head_source, head_status);

  // 2. Shoulder height (%H from heel).
  std::optional<double> shoulder_pct;
  std::string shoulder_status = stature_missing;
  if (r.has_stature && (ls.placed || rs.placed)) {
    const double sy = (ls.placed && rs.placed) ? 0.5 * (ls.y + rs.y) : (ls.placed ? ls.y : rs.y);
    shoulder_pct = pct_from_heel(sy);
    if (ls.placed != rs.placed) shoulder_status = "single shoulder placed";
  } else if (shoulder_status.empty()) {
    shoulder_status = "missing L/R Shoulder";
  }
  add_row("shoulder_height", "Shoulder height", "height", "%H", shoulder_pct,
          targets.shoulder_pct, targets.head_source, shoulder_status);

  // 3. Bust, Waist, Hip heights (%H from heel).
  add_row("bust_height", "Bust height", "height", "%H",
          bust.placed ? pct_from_heel(bust.y) : std::nullopt, targets.bust_pct,
          "Figure Lab station (72.0 %H)",
          !bust.placed ? (stature_missing.empty() ? "missing Bust" : stature_missing) : stature_missing);
  add_row("waist_height", "Waist height", "height", "%H",
          waist.placed ? pct_from_heel(waist.y) : std::nullopt, targets.waist_pct,
          "Figure Lab station (62.0 %H)",
          !waist.placed ? (stature_missing.empty() ? "missing Waist" : stature_missing) : stature_missing);
  add_row("hip_height", "Hip height", "height", "%H",
          hip.placed ? pct_from_heel(hip.y) : std::nullopt, targets.hip_pct,
          "Figure Lab station (52.0 %H)",
          !hip.placed ? (stature_missing.empty() ? "missing Hip" : stature_missing) : stature_missing);

  // 4. Crotch & Knee heights (%H from heel).
  add_row("crotch_height", "Crotch height (leg %)", "height", "%H",
          crotch.placed ? pct_from_heel(crotch.y) : std::nullopt, targets.crotch_pct,
          targets.head_source,
          !crotch.placed ? (stature_missing.empty() ? "missing Crotch" : stature_missing) : stature_missing);
  add_row("knee_height", "Knee height", "height", "%H",
          knee.placed ? pct_from_heel(knee.y) : std::nullopt, targets.knee_pct,
          targets.head_source,
          !knee.placed ? (stature_missing.empty() ? "missing Knee" : stature_missing) : stature_missing);

  // 5. Shoulder width (%H) + tilt.
  std::optional<double> shoulder_w_pct;
  std::string sw_status = stature_missing;
  if (ls.placed && rs.placed) {
    const double dx = rs.x - ls.x;
    const double dy = rs.y - ls.y;
    const double span = std::hypot(dx, dy);
    if (r.has_stature) shoulder_w_pct = pct_span(span);
    if (std::abs(dx) > 1e-6) {
      r.shoulder_tilt_deg = std::atan2(dy, dx) * 180.0 / kPi;
    }
  } else if (sw_status.empty()) {
    sw_status = "place both L & R Shoulders";
  }
  add_row("shoulder_width", "Shoulder width (L-R)", "width", "%H", shoulder_w_pct,
          targets.shoulder_width_pct, targets.build_source, sw_status);

  // 6. Optional Bust / Waist / Hip widths (%H) from manual spans.
  auto span_row = [&](const char* key, const char* label, const SketchMark& m,
                      std::optional<double> target, const std::string& target_src,
                      const char* name) {
    std::optional<double> w_pct;
    std::string note = stature_missing;
    if (!m.placed) {
      note = std::string("missing ") + name;
    } else if (!m.has_span()) {
      note = "drag L-R span for width";
    } else if (r.has_stature) {
      w_pct = pct_span(m.span_width_px());
    }
    add_row(key, label, "width", "%H", w_pct, target, target_src, note);
  };
  span_row("bust_width", "Bust width", bust, targets.bust_width_pct, targets.bust_source, "Bust");
  span_row("waist_width", "Waist width", waist, targets.waist_width_pct, targets.build_source,
           "Waist");
  span_row("hip_width", "Hip width", hip, targets.hip_width_pct, targets.build_source, "Hip");

  // 7. Dimensionless structural ratios.
  std::optional<double> w_to_h;
  if (waist.has_span() && hip.has_span()) {
    w_to_h = waist.span_width_px() / hip.span_width_px();
  }
  add_row("waist_to_hip", "Waist : Hip ratio", "ratio", "x", w_to_h, targets.waist_to_hip_ratio,
          targets.build_source, w_to_h ? "" : "needs Waist & Hip spans");

  std::optional<double> s_to_h;
  if (ls.placed && rs.placed && hip.has_span()) {
    const double sw = std::hypot(rs.x - ls.x, rs.y - ls.y);
    s_to_h = sw / hip.span_width_px();
  }
  add_row("shoulder_to_hip", "Shoulder : Hip ratio", "ratio", "x", s_to_h,
          targets.shoulder_to_hip_ratio, targets.build_source,
          s_to_h ? "" : "needs L/R Shoulders & Hip span");

  std::optional<double> leg_to_torso;
  std::string lt_note;
  if (chin.placed && crotch.placed && heel.placed && crotch.y > chin.y && heel.y > crotch.y) {
    leg_to_torso = (heel.y - crotch.y) / (crotch.y - chin.y);
  } else {
    lt_note = "needs Chin, Crotch, Heel";
  }
  add_row("leg_to_torso", "Leg : Torso ratio", "ratio", "x", leg_to_torso,
          targets.leg_to_torso_ratio, targets.head_source, lt_note);

  // Summary line.
  std::ostringstream sum;
  sum << r.placed_count << "/" << kSketchLandmarkCount << " landmarks";
  if (r.has_stature) {
    sum << " | stature " << fixed_str(r.stature_px, 0, false) << " px";
    if (card.height_cm && *card.height_cm > 0.0) {
      sum << " (" << fixed_str(*card.height_cm, 0, false) << " cm card)";
    }
  } else {
    sum << " | place Crown + Heel to establish stature";
  }
  if (r.measured_head_units) {
    sum << " | " << fixed_str(*r.measured_head_units, 2, false) << " heads";
    if (r.target_head_units && r.head_units_delta) {
      sum << " (target " << fixed_str(*r.target_head_units, 2, false) << ", "
          << fixed_str(*r.head_units_delta, 2, true) << ")";
    }
  }
  r.summary = sum.str();

  return r;
}

}  // namespace rp::dashboard::figure_lab
