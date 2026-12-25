#include "screens/figure_lab/core/m4.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace rp::dashboard::figure_lab {
namespace {

std::string fmt(double v, int digits = 3) {
  std::ostringstream os;
  os.setf(std::ios::fixed);
  os.precision(digits);
  os << v;
  return os.str();
}

void note_missing(std::vector<std::string>& missing, const char* name, const std::optional<double>& v) {
  if (!v) missing.emplace_back(name);
}

std::optional<double> mix_opt(const std::optional<double>& a, const std::optional<double>& b,
                              const std::optional<double>& c, const BlendWeights& w,
                              const std::array<bool, 3>& have) {
  double sum = 0;
  double wt = 0;
  if (have[0] && a) {
    sum += w.a * *a;
    wt += w.a;
  }
  if (have[1] && b) {
    sum += w.b * *b;
    wt += w.b;
  }
  if (have[2] && c) {
    sum += w.c * *c;
    wt += w.c;
  }
  if (wt <= 0) return std::nullopt;
  return sum / wt;
}

const std::optional<double>* span_field(const MeasuredSpans& s, const std::string& name) {
  if (name == "height") return &s.height;
  if (name == "bust_w") return &s.bust_w;
  if (name == "bust_d") return &s.bust_d;
  if (name == "waist_w") return &s.waist_w;
  if (name == "waist_d") return &s.waist_d;
  if (name == "hip_w") return &s.hip_w;
  if (name == "hip_d") return &s.hip_d;
  if (name == "shoulder_w") return &s.shoulder_w;
  if (name == "underbust_w") return &s.underbust_w;
  if (name == "leg_length") return &s.leg_length;
  return nullptr;
}

std::optional<double>* span_field_mut(MeasuredSpans& s, const std::string& name) {
  return const_cast<std::optional<double>*>(span_field(s, name));
}

}  // namespace

std::vector<std::string> missing_span_names(const MeasuredSpans& spans) {
  std::vector<std::string> missing;
  note_missing(missing, "height", spans.height);
  note_missing(missing, "bust_w", spans.bust_w);
  note_missing(missing, "bust_d", spans.bust_d);
  note_missing(missing, "waist_w", spans.waist_w);
  note_missing(missing, "waist_d", spans.waist_d);
  note_missing(missing, "hip_w", spans.hip_w);
  note_missing(missing, "hip_d", spans.hip_d);
  note_missing(missing, "shoulder_w", spans.shoulder_w);
  note_missing(missing, "underbust_w", spans.underbust_w);
  note_missing(missing, "leg_length", spans.leg_length);
  return missing;
}

ProxyFitNote proxy_fit_note(const MeasuredSpans& measured, const MeasuredSpans& proxy_read) {
  ProxyFitNote out;
  out.licence = "hand-made procedural proxy; no third-party base mesh";
  out.missing = missing_span_names(measured);
  if (!measured.height) {
    out.note = "proxy not fitted: height is not measured";
    return out;
  }
  const char* names[] = {"bust_w", "waist_w", "hip_w", "bust_d", "waist_d", "hip_d"};
  double sum = 0;
  int n = 0;
  for (const char* name : names) {
    const auto* m = span_field(measured, name);
    const auto* p = span_field(proxy_read, name);
    if (!m || !*m || !p || !*p || **m <= 0) continue;
    sum += std::abs(**p - **m) / **m;
    ++n;
  }
  if (n == 0) {
    out.note = "proxy built from height; no band span was measured, residual not computed";
    out.fitted = true;
    return out;
  }
  out.fitted = true;
  out.residual = sum / n;
  out.note = "proxy fit residual " + fmt(*out.residual, 4) + " from " + std::to_string(n) +
             " measured spans; " + out.licence;
  return out;
}

BlendResult blend_references(const std::array<BlendRef, kMaxBlendRefs>& refs, BlendWeights weights,
                             const std::vector<BlendLock>& locks) {
  BlendResult out;
  const double raw = std::max(0.0, weights.a) + std::max(0.0, weights.b) + std::max(0.0, weights.c);
  if (raw <= 0) {
    out.note = "blend weights are empty";
    return out;
  }
  out.weights = {std::max(0.0, weights.a) / raw, std::max(0.0, weights.b) / raw,
                 std::max(0.0, weights.c) / raw};
  std::array<bool, 3> have{refs[0].captured, refs[1].captured, refs[2].captured};
  for (int i = 0; i < 3; ++i) {
    if (!have[static_cast<std::size_t>(i)]) {
      out.missing.push_back(refs[static_cast<std::size_t>(i)].id.empty()
                                ? ("reference " + std::to_string(i + 1) + " not measured")
                                : (refs[static_cast<std::size_t>(i)].id + " not measured"));
    }
  }
  if (!have[0] && !have[1] && !have[2]) {
    out.note = "no reference is measured; blend not computed; missing references are not measured";
    return out;
  }
  auto mix_field = [&](const std::string& name) {
    for (const BlendLock& lock : locks) {
      if (lock.measurement != name) continue;
      if (lock.corner < 0 || lock.corner > 2 || !have[static_cast<std::size_t>(lock.corner)]) {
        return std::optional<double>{};
      }
      const auto* v = span_field(refs[static_cast<std::size_t>(lock.corner)].spans, name);
      return v ? *v : std::optional<double>{};
    }
    const auto* a = span_field(refs[0].spans, name);
    const auto* b = span_field(refs[1].spans, name);
    const auto* c = span_field(refs[2].spans, name);
    return mix_opt(a ? *a : std::nullopt, b ? *b : std::nullopt, c ? *c : std::nullopt, out.weights,
                   have);
  };
  const char* names[] = {"height", "bust_w", "bust_d", "waist_w", "waist_d",
                         "hip_w",  "hip_d",  "shoulder_w", "underbust_w", "leg_length"};
  for (const char* name : names) {
    if (auto* dst = span_field_mut(out.mixed, name)) *dst = mix_field(name);
  }
  out.mixed.unit = refs[0].captured ? refs[0].spans.unit
                                    : (refs[1].captured ? refs[1].spans.unit : refs[2].spans.unit);
  out.note = "blend of measured references only";
  if (!out.missing.empty()) out.note += "; missing references are named and not filled in";
  return out;
}

MatchReference match_this_reference(const FigureProfile& current, const MeasuredSpans& live,
                                    const BlendRef& reference) {
  MatchReference out;
  out.profile = current;
  if (!reference.captured) {
    out.note = "reference is not measured; match not applied";
    return out;
  }
  auto ratio = [](const std::optional<double>& ref, const std::optional<double>& live_v)
      -> std::optional<double> {
    if (!ref || !live_v || *live_v <= 0) return std::nullopt;
    return *ref / *live_v;
  };
  bool any = false;
  if (auto r = ratio(reference.spans.bust_w, live.bust_w)) {
    out.profile.band(Band::Bust).width = *r;
    any = true;
  }
  if (auto r = ratio(reference.spans.bust_d, live.bust_d)) {
    out.profile.band(Band::Bust).depth = *r;
    any = true;
  }
  if (auto r = ratio(reference.spans.waist_w, live.waist_w)) {
    out.profile.band(Band::Waist).width = *r;
    any = true;
  }
  if (auto r = ratio(reference.spans.waist_d, live.waist_d)) {
    out.profile.band(Band::Waist).depth = *r;
    any = true;
  }
  if (auto r = ratio(reference.spans.hip_w, live.hip_w)) {
    out.profile.band(Band::Hips).width = *r;
    any = true;
  }
  if (auto r = ratio(reference.spans.hip_d, live.hip_d)) {
    out.profile.band(Band::Hips).depth = *r;
    any = true;
  }
  if (auto r = ratio(reference.spans.height, live.height)) {
    out.profile.height_scale = *r;
    any = true;
  }
  if (!any) {
    out.note = "reference or current figure has no matching measured span; match not applied";
    return out;
  }
  out.applied = true;
  out.note = "matched measured spans from " + reference.id + "; no centimetre target invented";
  return out;
}

HandoffCard proportion_handoff(const std::string& id, const FigureProfile& before,
                               const FigureProfile& after, const MeasuredSpans& before_spans,
                               const MeasuredSpans& after_spans) {
  HandoffCard card;
  card.wrote_card = false;
  std::ostringstream json;
  json.setf(std::ios::fixed);
  json.precision(4);
  json << "{\"id\":\"" << id << "\",\"wrote_card\":false,\"deltas\":{";
  json << "\"height_scale\":" << (after.height_scale - before.height_scale);
  for (Band b : kBands) {
    json << ",\"" << band_name(b) << "_width\":" << (after.band(b).width - before.band(b).width);
    json << ",\"" << band_name(b) << "_depth\":" << (after.band(b).depth - before.band(b).depth);
  }
  json << "}}";
  card.json = json.str();
  std::ostringstream words;
  words << "Proposal for " << id << ". ";
  words << "Height scale " << fmt(before.height_scale) << " -> " << fmt(after.height_scale) << ". ";
  for (Band b : kBands) {
    words << band_name(b) << " width " << fmt(before.band(b).width) << " -> " << fmt(after.band(b).width)
          << ", depth " << fmt(before.band(b).depth) << " -> " << fmt(after.band(b).depth) << ". ";
  }
  if (!before_spans.waist_w || !after_spans.waist_w) {
    words << "Waist span was not measured on both sides. ";
  } else {
    words << "Waist span " << fmt(*before_spans.waist_w) << " -> " << fmt(*after_spans.waist_w);
    if (!before_spans.unit.empty()) words << " " << before_spans.unit;
    words << ". ";
  }
  words << "This is a proposal. The card is not written.";
  card.instructions = words.str();
  card.note = "handoff is a proposal; the card is not written";
  return card;
}

HeldOutAngle held_out_angle(std::optional<double> front_width, std::optional<double> side_width,
                            std::optional<double> three_quarter_width) {
  HeldOutAngle out;
  out.front_width = front_width;
  out.side_width = side_width;
  out.three_quarter_width = three_quarter_width;
  if (!front_width || !side_width) {
    out.note = "held-out angle: front or profile width is not measured; fit not run";
    return out;
  }
  if (!three_quarter_width) {
    out.note = "held-out three-quarter view is missing; only angles we have are used";
    return out;
  }
  const double predicted = std::sqrt(0.5 * (*front_width * *front_width + *side_width * *side_width));
  out.residual = *three_quarter_width - predicted;
  out.revealed = true;
  out.note = "held-out three-quarter residual " + fmt(*out.residual);
  return out;
}

const char* light_preset_name(LightName p) {
  switch (p) {
    case LightName::NeutralFlat: return "neutral flat";
    case LightName::TopDown: return "top-down";
    case LightName::Rim: return "rim";
    case LightName::Cel: return "cel";
  }
  return "?";
}

PoseGhost pose_corrected_ghost(const PoseChain& chain) {
  PoseGhost out;
  auto miss = [&](const char* name, const std::optional<double>& v) {
    if (!v) out.missing.emplace_back(name);
  };
  miss("crown", chain.crown);
  miss("neck", chain.neck);
  miss("waist", chain.waist);
  miss("hip", chain.hip);
  miss("knee", chain.knee);
  miss("ankle", chain.ankle);
  miss("floor", chain.floor);
  if (!out.missing.empty()) {
    out.note = "pose-corrected ghost not drawn: stored marks missing (" + out.missing.front();
    for (std::size_t i = 1; i < out.missing.size(); ++i) out.note += ", " + out.missing[i];
    out.note += ")";
    return out;
  }
  const double segs[] = {std::abs(*chain.crown - *chain.neck), std::abs(*chain.neck - *chain.waist),
                         std::abs(*chain.waist - *chain.hip), std::abs(*chain.hip - *chain.knee),
                         std::abs(*chain.knee - *chain.ankle), std::abs(*chain.ankle - *chain.floor)};
  double sum = 0;
  for (double s : segs) sum += s;
  out.chain_length = sum;
  out.planted_stature = std::abs(*chain.crown - *chain.floor);
  out.drawn = true;
  out.note = "correction: stored segments straightened and feet planted; original stays the evidence";
  return out;
}

SpanGap wire_vs_texture(std::optional<double> wire, std::optional<double> texture, bool line_layer) {
  SpanGap out;
  out.wire = wire;
  out.texture = texture;
  if (!line_layer && !wire) {
    out.note = "wire vs texture: 2D needs a line layer; not measured";
    return out;
  }
  if (!wire) {
    out.note = "wire span is not measured";
    return out;
  }
  if (!texture) {
    out.note = "texture span is not measured";
    return out;
  }
  out.gap = *texture - *wire;
  out.note = "wire " + fmt(*wire) + ", texture " + fmt(*texture) + ", gap " + fmt(*out.gap);
  return out;
}

SyncedYaw synced_turntable(double yaw_deg, const std::vector<std::string>& loaded_ids,
                           const std::vector<std::string>& unloaded_ids) {
  SyncedYaw out;
  out.yaw_deg = yaw_deg;
  out.models_shown = static_cast<int>(loaded_ids.size());
  out.missing = unloaded_ids;
  if (loaded_ids.empty()) {
    out.note = "synced turntable: no model loaded";
    return out;
  }
  out.note = "synced yaw " + fmt(yaw_deg, 1) + " deg on " + std::to_string(loaded_ids.size()) + " model(s)";
  if (!unloaded_ids.empty()) out.note += "; models not loaded are named";
  return out;
}

CastRipple cast_ripple(const std::vector<RippleFigure>& cast, const std::string& current_id,
                       double height_scale) {
  CastRipple out;
  out.wrote = false;
  out.figures = cast;
  for (RippleFigure& f : out.figures) {
    if (f.id != current_id) continue;
    f.edited = true;
    if (f.height_cm) {
      f.height_cm = *f.height_cm * height_scale;
      out.edited_height_cm = f.height_cm;
    }
  }
  if (!out.edited_height_cm) {
    out.note = "cast ripple: current height is not on the card; distribution not shifted";
    return out;
  }
  double best = 1e300;
  for (const RippleFigure& f : out.figures) {
    if (f.id == current_id || !f.height_cm) continue;
    const double d = std::abs(*f.height_cm - *out.edited_height_cm);
    if (d < best) {
      best = d;
      out.nearest_id = f.id;
      out.nearest_delta_cm = *out.edited_height_cm - *f.height_cm;
    }
  }
  out.note = "uncommitted edit injected into the lineup; nothing written";
  if (out.nearest_id.empty()) out.note += "; no neighbour with a card height";
  else out.note += "; nearest neighbour " + out.nearest_id;
  return out;
}

MannequinPlace empty_cell_mannequin(const std::string& x, const std::string& y,
                                    std::optional<double> height_cm) {
  MannequinPlace out;
  out.x = x;
  out.y = y;
  out.height_cm = height_cm;
  out.placed = true;
  if (!height_cm) {
    out.note = "empty cell " + x + " x " + y +
               ": mannequin placed at unit height; no card height and no B/W/H for an empty cell";
  } else {
    out.note = "empty cell " + x + " x " + y + ": mannequin at the given height; B/W/H not measured";
  }
  return out;
}

HeightSplit spend_extra_height(std::optional<double> extra, double divider,
                               std::optional<double> knee_mark) {
  HeightSplit out;
  out.extra = extra;
  if (!extra) {
    out.note = "extra height is not measured";
    return out;
  }
  if (!knee_mark) {
    out.note = "knee mark is missing; height divider not applied";
    return out;
  }
  const double t = std::clamp(divider, 0.0, 1.0);
  out.legs = *extra * t;
  out.torso = *extra * (1.0 - t);
  out.note = "extra height split with feet planted; knee mark present";
  return out;
}

std::vector<std::string> turnaround_plate_names() {
  return {"front", "left", "back", "right", "head-front", "head-profile", "ticks"};
}

}  // namespace rp::dashboard::figure_lab
