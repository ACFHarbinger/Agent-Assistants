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
// nine in ten of the gaps written in them are one of its values. Compact is half of it
// and Spacious one and a half times it.
struct Gap {
  const char* name;
  int compact;
  int comfortable;
  int spacious;
};

constexpr Gap kSpace[] = {
    {"space_xxs", 1, 2, 3},  {"space_xs", 2, 4, 6},   {"space_sm", 3, 6, 9},    {"space_md", 4, 8, 12},
    {"space_lg", 5, 10, 15}, {"space_xl", 6, 12, 18}, {"space_xxl", 8, 16, 24}, {"space_xxxl", 12, 24, 36},
};

constexpr int kSmallestText = 8;
constexpr int kFocusWidth = 2;

}  // namespace

std::map<std::string, int> resolved_metrics(const ThemeOptions& raw_options) {
  const ThemeOptions opts = normalize_theme_options(raw_options);
  const DensityMetrics dm = metrics_for_density(opts.density);
  std::map<std::string, int> m;
  for (const Step& step : kType) {
    m[step.name] = std::max(kSmallestText, static_cast<int>(std::llround(step.px * opts.font_scale)));
  }
  for (const Gap& gap : kSpace) {
    m[gap.name] = opts.density == UiDensity::Compact    ? gap.compact
                  : opts.density == UiDensity::Spacious ? gap.spacious
                                                        : gap.comfortable;
  }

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
    for (const Gap& gap : kSpace) names.emplace_back(gap.name);
    for (const char* name : {"row_height", "btn_pad_v", "btn_pad_h", "input_pad_v", "input_pad_h",
                             "card_pad", "radius_xs", "radius_sm", "radius_md", "focus_width"}) {
      names.emplace_back(name);
    }
    return names;
  }();
  return kNames;
}

}  // namespace rp::dashboard
