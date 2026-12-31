#include "stats_model.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <sstream>

namespace rp::dashboard::stats {

bool parse_stats_report(const json_lite::Value& root, StatsReport& out) {
  if (!root.is_object()) return false;
  out = StatsReport{};
  out.events = root.int_or("events");
  out.runs = root.int_or("runs");
  out.wins = root.int_or("wins");
  out.losses = root.int_or("losses");
  out.fights = root.int_or("fights");
  if (const auto* v = root.find("win_rate")) {
    if (v->is_number()) {
      out.win_rate = v->type == json_lite::Value::Type::Int
                         ? static_cast<double>(v->int_val)
                         : v->double_val;
    }
  }
  if (const auto* cards = root.find("cards")) {
    if (cards->is_array()) {
      for (const auto& c : cards->arr_val) {
        out.cards.push_back({c.string_or("id"), c.int_or("count")});
      }
    }
  }
  if (const auto* bands = root.find("bands")) {
    if (bands->is_array()) {
      for (const auto& b : bands->arr_val) {
        out.bands.push_back({b.int_or("band"), b.int_or("count")});
      }
    }
  }
  if (const auto* enc = root.find("encounters")) {
    if (enc->is_array()) {
      for (const auto& e : enc->arr_val) {
        out.encounters.push_back({e.string_or("id"), e.int_or("wins"), e.int_or("losses")});
      }
    }
  }
  out.rejected_lines = root.int_or("rejected_lines");
  out.source = root.string_or("source");
  if (const auto* bench = root.find("benchmarks")) {
    if (bench->is_array()) {
      for (const auto& b : bench->arr_val) {
        BenchmarkRow row;
        row.name = b.string_or("name");
        if (const auto* g = b.find("games_per_min")) {
          row.games_per_min = g->type == json_lite::Value::Type::Int
                                  ? static_cast<double>(g->int_val)
                                  : g->double_val;
        }
        row.lines = b.int_or("lines");
        row.verdict = b.string_or("verdict");
        row.source = b.string_or("source");
        out.benchmarks.push_back(std::move(row));
      }
    }
  }
  out.disclaimer = root.string_or("disclaimer");
  return true;
}

std::string format_win_rate(const std::optional<double>& rate) {
  if (!rate.has_value()) return "no finished runs";
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%.1f%%", *rate * 100.0);
  return buf;
}

std::string format_encounter_rate(int64_t wins, int64_t losses) {
  const int64_t total = wins + losses;
  if (total <= 0) return "—";
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%lld%%", static_cast<long long>((wins * 100) / total));
  return buf;
}

json_lite::Value build_ingest_payload(const std::string& text, const std::string& path) {
  std::vector<std::pair<std::string, json_lite::Value>> fields;
  if (!text.empty()) fields.emplace_back("text", json_lite::Value::string(text));
  if (!path.empty()) fields.emplace_back("path", json_lite::Value::string(path));
  return json_lite::Value::object(std::move(fields));
}

// ---------------------------------------------------------------------------
// HITL Colour Study (#648)
// ---------------------------------------------------------------------------

namespace {

constexpr double kPi = 3.14159265358979323846;

double srgb_to_linear(uint8_t c) {
  const double v = static_cast<double>(c) / 255.0;
  return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
}

uint8_t linear_to_srgb(double v) {
  const double clamped = std::clamp(v, 0.0, 1.0);
  const double s = clamped <= 0.0031308 ? 12.92 * clamped
                                        : 1.055 * std::pow(clamped, 1.0 / 2.4) - 0.055;
  return static_cast<uint8_t>(std::clamp(std::llround(s * 255.0), 0LL, 255LL));
}

RgbColor oklab_to_rgb(LabColor lab) {
  const double l_ = lab.L + 0.3963377774 * lab.a + 0.2158037573 * lab.b;
  const double m_ = lab.L - 0.1055613458 * lab.a - 0.0638541728 * lab.b;
  const double s_ = lab.L - 0.0894841775 * lab.a - 1.2914855480 * lab.b;

  const double l = l_ * l_ * l_;
  const double m = m_ * m_ * m_;
  const double s = s_ * s_ * s_;

  const double r = +4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s;
  const double g = -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s;
  const double b = -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s;
  return {linear_to_srgb(r), linear_to_srgb(g), linear_to_srgb(b)};
}

double oklab_sq_dist(const LabColor& a, const LabColor& b) {
  const double dL = a.L - b.L;
  const double da = a.a - b.a;
  const double db = a.b - b.b;
  return dL * dL + da * da + db * db;
}

std::string default_role_for_index(int idx, int total) {
  if (total == 5) {
    switch (idx) {
      case 0: return "1 · Deepest";
      case 1: return "2 · Shadow";
      case 2: return "3 · Midtone";
      case 3: return "4 · Lit";
      case 4: return "5 · Highlight";
      default: break;
    }
  }
  return "Swatch " + std::to_string(idx + 1);
}

std::string build_bias_summary(double mean_hue_deg, bool hue_meaningful,
                               double mean_chroma_delta, double mean_value_delta) {
  std::vector<std::string> notes;
  if (hue_meaningful && std::abs(mean_hue_deg) >= 4.0) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%+.1f° hue (%s)", mean_hue_deg,
                  mean_hue_deg > 0.0 ? "CW / warmer" : "CCW / cooler");
    notes.emplace_back(buf);
  } else if (hue_meaningful) {
    notes.emplace_back("balanced hue");
  }

  if (std::abs(mean_chroma_delta) >= 4.0) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%+.1f%% sat (%s)", mean_chroma_delta,
                  mean_chroma_delta > 0.0 ? "over-saturated" : "muted");
    notes.emplace_back(buf);
  } else {
    notes.emplace_back("balanced sat");
  }

  if (std::abs(mean_value_delta) >= 3.5) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%+.1f%% value (%s)", mean_value_delta,
                  mean_value_delta > 0.0 ? "too bright" : "too dark");
    notes.emplace_back(buf);
  } else {
    notes.emplace_back("balanced value");
  }

  std::ostringstream oss;
  for (size_t i = 0; i < notes.size(); ++i) {
    if (i > 0) oss << " · ";
    oss << notes[i];
  }
  return oss.str();
}

}  // namespace

HsvColor rgb_to_hsv(RgbColor rgb) {
  const double r = static_cast<double>(rgb.r) / 255.0;
  const double g = static_cast<double>(rgb.g) / 255.0;
  const double b = static_cast<double>(rgb.b) / 255.0;
  const double cmax = std::max({r, g, b});
  const double cmin = std::min({r, g, b});
  const double delta = cmax - cmin;

  double h = 0.0;
  if (delta > 1e-9) {
    if (cmax == r) {
      h = 60.0 * std::fmod((g - b) / delta, 6.0);
    } else if (cmax == g) {
      h = 60.0 * (((b - r) / delta) + 2.0);
    } else {
      h = 60.0 * (((r - g) / delta) + 4.0);
    }
    if (h < 0.0) h += 360.0;
  }
  const double s = cmax > 1e-9 ? (delta / cmax) * 100.0 : 0.0;
  const double v = cmax * 100.0;
  return {h, s, v};
}

RgbColor hsv_to_rgb(HsvColor hsv) {
  double h = std::fmod(hsv.h, 360.0);
  if (h < 0.0) h += 360.0;
  const double s = std::clamp(hsv.s, 0.0, 100.0) / 100.0;
  const double v = std::clamp(hsv.v, 0.0, 100.0) / 100.0;

  const double c = v * s;
  const double x = c * (1.0 - std::abs(std::fmod(h / 60.0, 2.0) - 1.0));
  const double m = v - c;

  double rp = 0.0, gp = 0.0, bp = 0.0;
  if (h < 60.0) {
    rp = c; gp = x; bp = 0.0;
  } else if (h < 120.0) {
    rp = x; gp = c; bp = 0.0;
  } else if (h < 180.0) {
    rp = 0.0; gp = c; bp = x;
  } else if (h < 240.0) {
    rp = 0.0; gp = x; bp = c;
  } else if (h < 300.0) {
    rp = x; gp = 0.0; bp = c;
  } else {
    rp = c; gp = 0.0; bp = x;
  }
  auto to_byte = [](double val) -> uint8_t {
    return static_cast<uint8_t>(std::clamp(std::llround(val * 255.0), 0LL, 255LL));
  };
  return {to_byte(rp + m), to_byte(gp + m), to_byte(bp + m)};
}

LabColor rgb_to_oklab(RgbColor rgb) {
  const double r = srgb_to_linear(rgb.r);
  const double g = srgb_to_linear(rgb.g);
  const double b = srgb_to_linear(rgb.b);

  const double l = 0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b;
  const double m = 0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b;
  const double s = 0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b;

  const double l_ = std::cbrt(l);
  const double m_ = std::cbrt(m);
  const double s_ = std::cbrt(s);

  return {
      0.2104542553 * l_ + 0.7936177850 * m_ - 0.0040720468 * s_,
      1.9779984951 * l_ - 2.4285922050 * m_ + 0.4505937099 * s_,
      0.0259040371 * l_ + 0.7827717662 * m_ - 0.8086757660 * s_,
  };
}

OkLchColor oklab_to_oklch(LabColor oklab) {
  const double C = std::hypot(oklab.a, oklab.b);
  double h_deg = std::atan2(oklab.b, oklab.a) * (180.0 / kPi);
  if (h_deg < 0.0) h_deg += 360.0;
  return {oklab.L, C, h_deg};
}

LabColor rgb_to_cielab(RgbColor rgb) {
  const double r = srgb_to_linear(rgb.r);
  const double g = srgb_to_linear(rgb.g);
  const double b = srgb_to_linear(rgb.b);

  // sRGB D65 -> CIE XYZ normalized by D65 whitepoint (0.95047, 1.00000, 1.08883)
  const double x = (0.4124564 * r + 0.3575761 * g + 0.1804375 * b) / 0.95047;
  const double y = (0.2126729 * r + 0.7151522 * g + 0.0721750 * b) / 1.00000;
  const double z = (0.0193339 * r + 0.1191920 * g + 0.9503041 * b) / 1.08883;

  auto f = [](double t) {
    constexpr double kDelta = 6.0 / 29.0;
    return t > (kDelta * kDelta * kDelta)
               ? std::cbrt(t)
               : (t / (3.0 * kDelta * kDelta)) + (4.0 / 29.0);
  };
  const double fx = f(x);
  const double fy = f(y);
  const double fz = f(z);

  return {116.0 * fy - 16.0, 500.0 * (fx - fy), 200.0 * (fy - fz)};
}

double delta_e_cie76(RgbColor a, RgbColor b) {
  const LabColor la = rgb_to_cielab(a);
  const LabColor lb = rgb_to_cielab(b);
  const double dL = la.L - lb.L;
  const double da = la.a - lb.a;
  const double db = la.b - lb.b;
  return std::sqrt(dL * dL + da * da + db * db);
}

double oklab_distance(RgbColor a, RgbColor b) {
  const LabColor la = rgb_to_oklab(a);
  const LabColor lb = rgb_to_oklab(b);
  return std::sqrt(oklab_sq_dist(la, lb));
}

double delta_e_oklab(RgbColor a, RgbColor b) { return 100.0 * oklab_distance(a, b); }

double signed_hue_delta_deg(double user_h_deg, double target_h_deg) {
  double d = std::fmod(user_h_deg - target_h_deg + 540.0, 360.0) - 180.0;
  if (d <= -180.0) d += 360.0;
  return d;
}

std::string format_hex(RgbColor rgb) {
  char buf[16];
  std::snprintf(buf, sizeof(buf), "#%02x%02x%02x",
                static_cast<unsigned>(rgb.r),
                static_cast<unsigned>(rgb.g),
                static_cast<unsigned>(rgb.b));
  return buf;
}

const std::vector<ColourStudyPack>& builtin_colour_study_packs() {
  static const std::vector<ColourStudyPack> kPacks = {
      {
          "velvet-dusk",
          "Velvet Dusk Courtyard",
          "Twilight indigo sky, plum shadow, slate masonry, moss trim, and amber lantern glow.",
          "courtyard",
          {
              {"1 · Plum Shadow", RgbColor{40, 29, 54}},
              {"2 · Twilight Sky", RgbColor{67, 63, 108}},
              {"3 · Slate Stone", RgbColor{116, 114, 134}},
              {"4 · Moss Trim", RgbColor{92, 132, 98}},
              {"5 · Lantern Glow", RgbColor{238, 173, 86}},
          },
      },
      {
          "ochre-sandstone",
          "Sunlit Ochre Archway",
          "Umber crevice, cool sky bounce, terracotta brick, sunlit ochre wall, and chalk highlight.",
          "archway",
          {
              {"1 · Umber Crevice", RgbColor{56, 36, 28}},
              {"2 · Sky Bounce", RgbColor{96, 136, 174}},
              {"3 · Terracotta", RgbColor{174, 86, 62}},
              {"4 · Sunlit Ochre", RgbColor{218, 168, 88}},
              {"5 · Chalk Rim", RgbColor{244, 232, 206}},
          },
      },
      {
          "pine-copper",
          "Misty Pine & Copper",
          "Deep pine silhouette, cold slate ridge, lichen sage, verdigris mist, and burnished copper.",
          "ridge",
          {
              {"1 · Deep Pine", RgbColor{26, 46, 41}},
              {"2 · Cold Slate", RgbColor{74, 88, 104}},
              {"3 · Verdigris Mist", RgbColor{118, 164, 152}},
              {"4 · Lichen Sage", RgbColor{164, 186, 146}},
              {"5 · Copper Rim", RgbColor{216, 126, 74}},
          },
      },
      {
          "crimson-iron",
          "Crimson Silk & Iron",
          "Oxblood fold, gunmetal steel, carmine drape, dusty rose bounce, and ivory specular.",
          "drapery",
          {
              {"1 · Oxblood Fold", RgbColor{68, 22, 32}},
              {"2 · Gunmetal Steel", RgbColor{78, 86, 98}},
              {"3 · Carmine Drape", RgbColor{168, 44, 58}},
              {"4 · Dusty Rose", RgbColor{202, 134, 142}},
              {"5 · Ivory Specular", RgbColor{242, 234, 222}},
          },
      },
      {
          "moonlit-tidepool",
          "Moonlit Tidepool",
          "Abyssal teal, wet basalt, bioluminescent cyan, seafoam wash, and silver moonbeam.",
          "tidepool",
          {
              {"1 · Abyssal Teal", RgbColor{18, 42, 56}},
              {"2 · Wet Basalt", RgbColor{58, 68, 82}},
              {"3 · Biolume Cyan", RgbColor{56, 182, 188}},
              {"4 · Seafoam Wash", RgbColor{136, 206, 198}},
              {"5 · Moonbeam", RgbColor{228, 236, 244}},
          },
      },
  };
  return kPacks;
}

std::vector<StudySwatchTarget> extract_palette_kmeans(const std::vector<RgbColor>& pixels, int k) {
  const int count = std::max(1, k);
  if (pixels.empty()) {
    std::vector<StudySwatchTarget> fallback;
    for (int i = 0; i < count; ++i) {
      const uint8_t v = static_cast<uint8_t>(36 + (i * 180) / std::max(1, count - 1));
      fallback.push_back({default_role_for_index(i, count), RgbColor{v, v, v}});
    }
    return fallback;
  }

  std::vector<LabColor> labs;
  labs.reserve(pixels.size());
  for (const RgbColor& px : pixels) labs.push_back(rgb_to_oklab(px));

  // Deterministic seed 0: pixel nearest the median lightness index.
  std::vector<size_t> order(labs.size());
  for (size_t i = 0; i < labs.size(); ++i) order[i] = i;
  std::nth_element(order.begin(), order.begin() + order.size() / 2, order.end(),
                   [&](size_t a, size_t b) { return labs[a].L < labs[b].L; });
  std::vector<LabColor> centroids;
  centroids.reserve(static_cast<size_t>(count));
  centroids.push_back(labs[order[order.size() / 2]]);

  // Farthest-point seeding in OKLab space for distinct representative swatches.
  std::vector<double> min_dist(labs.size(), std::numeric_limits<double>::max());
  for (int c = 1; c < count; ++c) {
    const LabColor& prev = centroids.back();
    size_t best_idx = 0;
    double best_d = -1.0;
    for (size_t i = 0; i < labs.size(); ++i) {
      const double d = oklab_sq_dist(labs[i], prev);
      if (d < min_dist[i]) min_dist[i] = d;
      if (min_dist[i] > best_d) {
        best_d = min_dist[i];
        best_idx = i;
      }
    }
    centroids.push_back(labs[best_idx]);
  }

  // 12 Lloyd iterations in OKLab space.
  std::vector<int> assign(labs.size(), 0);
  for (int iter = 0; iter < 12; ++iter) {
    std::vector<double> sumL(static_cast<size_t>(count), 0.0);
    std::vector<double> sumA(static_cast<size_t>(count), 0.0);
    std::vector<double> sumB(static_cast<size_t>(count), 0.0);
    std::vector<int> n_pts(static_cast<size_t>(count), 0);

    for (size_t i = 0; i < labs.size(); ++i) {
      int best_c = 0;
      double best_d = oklab_sq_dist(labs[i], centroids[0]);
      for (int c = 1; c < count; ++c) {
        const double d = oklab_sq_dist(labs[i], centroids[static_cast<size_t>(c)]);
        if (d < best_d) {
          best_d = d;
          best_c = c;
        }
      }
      assign[i] = best_c;
      const auto cu = static_cast<size_t>(best_c);
      sumL[cu] += labs[i].L;
      sumA[cu] += labs[i].a;
      sumB[cu] += labs[i].b;
      n_pts[cu] += 1;
    }

    for (int c = 0; c < count; ++c) {
      const auto cu = static_cast<size_t>(c);
      if (n_pts[cu] > 0) {
        const double inv = 1.0 / static_cast<double>(n_pts[cu]);
        centroids[cu] = {sumL[cu] * inv, sumA[cu] * inv, sumB[cu] * inv};
      }
    }
  }

  std::sort(centroids.begin(), centroids.end(),
            [](const LabColor& x, const LabColor& y) { return x.L < y.L; });

  std::vector<StudySwatchTarget> out;
  out.reserve(static_cast<size_t>(count));
  for (int i = 0; i < count; ++i) {
    out.push_back({default_role_for_index(i, count),
                   oklab_to_rgb(centroids[static_cast<size_t>(i)])});
  }
  return out;
}

ColourStudySession::ColourStudySession() {
  load_pack(builtin_colour_study_packs().front());
}

void ColourStudySession::init_user_swatches() {
  user_swatches_.assign(target_swatches_.size(), RgbColor{128, 128, 128});
  locked_ = false;
  last_eval_.reset();
}

void ColourStudySession::load_pack(const ColourStudyPack& pack) {
  study_id_ = pack.id;
  study_title_ = pack.title;
  study_subtitle_ = pack.subtitle;
  scene_kind_ = pack.scene_kind;
  is_custom_ = false;
  target_swatches_ = pack.swatches;
  round_number_ = static_cast<int>(history_.size()) + 1;
  init_user_swatches();
}

void ColourStudySession::load_custom_study(const std::string& title,
                                           const std::vector<StudySwatchTarget>& targets) {
  study_id_ = "custom";
  study_title_ = title.empty() ? "Custom Image Study" : title;
  study_subtitle_ = "5 representative swatches extracted in memory — hidden until locked.";
  scene_kind_ = "custom";
  is_custom_ = true;
  target_swatches_ = targets;
  if (target_swatches_.empty()) {
    target_swatches_ = extract_palette_kmeans({}, kColourStudySwatches);
  }
  round_number_ = static_cast<int>(history_.size()) + 1;
  init_user_swatches();
}

std::vector<std::string> ColourStudySession::swatch_roles() const {
  std::vector<std::string> roles;
  roles.reserve(target_swatches_.size());
  for (const auto& t : target_swatches_) roles.push_back(t.role);
  return roles;
}

void ColourStudySession::set_user_swatch(int index, RgbColor rgb) {
  if (locked_) return;
  if (index < 0 || index >= static_cast<int>(user_swatches_.size())) return;
  user_swatches_[static_cast<size_t>(index)] = rgb;
}

void ColourStudySession::reset_attempt() {
  round_number_ = static_cast<int>(history_.size()) + 1;
  init_user_swatches();
}

const StudyEvaluation& ColourStudySession::lock_and_evaluate() {
  if (locked_ && last_eval_.has_value()) return *last_eval_;

  locked_ = true;
  StudyEvaluation eval;
  const size_t n = target_swatches_.size();
  eval.swatches.reserve(n);

  double sum_cie = 0.0;
  double sum_ok = 0.0;
  double sum_acc = 0.0;
  double max_cie = 0.0;
  double sum_chroma = 0.0;
  double sum_value = 0.0;
  double hue_sin = 0.0;
  double hue_cos = 0.0;
  double hue_weight_sum = 0.0;

  for (size_t i = 0; i < n; ++i) {
    const RgbColor user_rgb = user_swatches_[i];
    const RgbColor target_rgb = target_swatches_[i].color;

    const double cie = delta_e_cie76(user_rgb, target_rgb);
    const double ok_raw = oklab_distance(user_rgb, target_rgb);
    const double ok_scaled = 100.0 * ok_raw;
    const double acc = 100.0 * std::exp(-cie / 22.0);

    const HsvColor u_hsv = rgb_to_hsv(user_rgb);
    const HsvColor t_hsv = rgb_to_hsv(target_rgb);
    const LabColor u_ok = rgb_to_oklab(user_rgb);
    const LabColor t_ok = rgb_to_oklab(target_rgb);
    const OkLchColor u_lch = oklab_to_oklch(u_ok);
    const OkLchColor t_lch = oklab_to_oklch(t_ok);

    const bool hue_ok = (t_lch.C > 0.025 && u_lch.C > 0.025);
    const double dh = hue_ok ? signed_hue_delta_deg(u_lch.h_deg, t_lch.h_deg) : 0.0;
    const double d_chroma = u_hsv.s - t_hsv.s;
    const double d_value = (u_ok.L - t_ok.L) * 100.0;

    SwatchDelta sd;
    sd.role = target_swatches_[i].role;
    sd.user_rgb = user_rgb;
    sd.target_rgb = target_rgb;
    sd.delta_e_cie76 = cie;
    sd.delta_e_oklab = ok_scaled;
    sd.oklab_raw = ok_raw;
    sd.hue_shift_deg = dh;
    sd.hue_meaningful = hue_ok;
    sd.chroma_delta = d_chroma;
    sd.value_delta = d_value;
    sd.accuracy_pct = acc;
    eval.swatches.push_back(std::move(sd));

    sum_cie += cie;
    sum_ok += ok_scaled;
    sum_acc += acc;
    max_cie = std::max(max_cie, cie);
    sum_chroma += d_chroma;
    sum_value += d_value;

    if (hue_ok) {
      const double rad = dh * (kPi / 180.0);
      const double w = std::max(0.025, t_lch.C);
      hue_sin += w * std::sin(rad);
      hue_cos += w * std::cos(rad);
      hue_weight_sum += w;
    }
  }

  if (n > 0) {
    const double inv = 1.0 / static_cast<double>(n);
    eval.mean_delta_e_cie76 = sum_cie * inv;
    eval.mean_delta_e_oklab = sum_ok * inv;
    eval.overall_accuracy_pct = sum_acc * inv;
    eval.max_delta_e_cie76 = max_cie;
    eval.mean_chroma_delta = sum_chroma * inv;
    eval.mean_value_delta = sum_value * inv;
  }
  if (hue_weight_sum > 0.0) {
    eval.hue_bias_meaningful = true;
    eval.mean_hue_shift_deg = std::atan2(hue_sin, hue_cos) * (180.0 / kPi);
  }
  eval.bias_summary = build_bias_summary(eval.mean_hue_shift_deg, eval.hue_bias_meaningful,
                                         eval.mean_chroma_delta, eval.mean_value_delta);

  last_eval_ = eval;
  history_.push_back(StudyHistoryEntry{
      round_number_,
      study_title_,
      eval.overall_accuracy_pct,
      eval.mean_delta_e_cie76,
      eval.mean_delta_e_oklab,
      eval.mean_hue_shift_deg,
      eval.hue_bias_meaningful,
      eval.mean_chroma_delta,
      eval.mean_value_delta,
      eval.bias_summary,
  });
  return *last_eval_;
}

std::optional<std::vector<StudySwatchTarget>> ColourStudySession::revealed_targets() const {
  if (!locked_) return std::nullopt;
  return target_swatches_;
}

std::optional<StudyEvaluation> ColourStudySession::evaluation() const {
  if (!locked_) return std::nullopt;
  return last_eval_;
}

}  // namespace rp::dashboard::stats
