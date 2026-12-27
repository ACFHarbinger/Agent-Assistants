#include "core/theme_metrics.hpp"

#include <algorithm>
#include <cmath>

namespace rp::dashboard {

namespace {

struct Step {
  const char* name;
  int px;
};

// Text sizes at 100%.
constexpr Step kType[] = {
    {"fs_micro", 10}, {"fs_caption", 11}, {"fs_small", 12},
    {"fs_body", 13},  {"fs_title", 16},   {"fs_display", 22},
};

// Layout gaps and margins, by density. Comfortable is the scale the screens were drawn with:
// nine in ten of the gaps written in them are one of its values. The other densities are
// gap_percent() of it.
constexpr Step kSpace[] = {
    {"space_xxs", 2}, {"space_xs", 4},  {"space_sm", 6},   {"space_md", 8},
    {"space_lg", 10}, {"space_xl", 12}, {"space_xxl", 16}, {"space_xxxl", 24},
};

constexpr int kSmallestText = 8;
constexpr int kFocusWidth = 2;

}  // namespace

int gap_percent(UiDensity density) {
  switch (density) {
    case UiDensity::Compact:
      return 50;
    case UiDensity::Spacious:
      return 150;
    case UiDensity::Comfortable:
      break;
  }
  return 100;
}

int density_gap(int px, int percent) {
  if (px <= 0) return px;
  return std::max(1, static_cast<int>(std::lround(px * percent / 100.0)));
}

std::map<std::string, int> resolved_metrics(const ThemeOptions& raw_options) {
  const ThemeOptions opts = normalize_theme_options(raw_options);
  const DensityMetrics dm = metrics_for_density(opts.density);
  std::map<std::string, int> m;
  for (const Step& step : kType) {
    m[step.name] = std::max(kSmallestText, static_cast<int>(std::llround(step.px * opts.font_scale)));
  }
  m["gap_percent"] = gap_percent(opts.density);
  for (const Step& gap : kSpace) m[gap.name] = density_gap(gap.px, m["gap_percent"]);

  m["row_height"] = dm.row_height;
  m["btn_pad_v"] = dm.btn_pad_v;
  m["btn_pad_h"] = dm.btn_pad_h;
  m["input_pad_v"] = std::max(3, dm.btn_pad_v - 1);
  m["input_pad_h"] = std::max(6, dm.btn_pad_h - 3);
  m["card_pad"] = dm.card_pad;

  // A chosen corner may go down to square; the density's own never goes below a visible curve.
  const bool chosen = opts.corner_radius >= 0;
  m["radius_md"] = chosen ? opts.corner_radius : dm.radius;
  m["radius_sm"] = std::max(chosen ? 0 : 4, m["radius_md"] - 2);
  m["radius_xs"] = std::max(chosen ? 0 : 2, m["radius_sm"] - 2);

  m["focus_width"] = kFocusWidth;
  return m;
}

const std::vector<std::string>& metric_names() {
  static const std::vector<std::string> kNames = [] {
    std::vector<std::string> names;
    for (const Step& step : kType) names.emplace_back(step.name);
    for (const Step& gap : kSpace) names.emplace_back(gap.name);
    names.emplace_back("gap_percent");
    for (const char* name : {"row_height", "btn_pad_v", "btn_pad_h", "input_pad_v", "input_pad_h",
                             "card_pad", "radius_xs", "radius_sm", "radius_md", "focus_width"}) {
      names.emplace_back(name);
    }
    return names;
  }();
  return kNames;
}

}  // namespace rp::dashboard
