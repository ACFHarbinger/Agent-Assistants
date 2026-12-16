#include "core/theme.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

#include "core/theme_detail.hpp"

namespace rp::dashboard {

using detail_theme::Rgb;
using detail_theme::parse_hex_rgb;

namespace {

constexpr ThemePalette kObsidian = {
    "obsidian",
    "Obsidian",
    "#090e1a",  // bg
    "#0f172a",  // bg_raised (@surface)
    "#162033",  // bg_input (@surface_alt)
    "#1e293b",  // border
    "#f8fafc",  // text
    "#94a3b8",  // text_muted (@muted)
    "#6366f1",  // accent (Indigo)
    "#818cf8",  // accent_hover
    "#ffffff",  // accent_text
    "#162033",  // disabled_bg
    "#475569",  // disabled_text
    "#0f172a",  // header_section
    "#1e293b",  // header_border
    "#450a0a",  // banner_bg
    "#ef4444",  // banner_border
    "#fca5a5",  // banner_text
    "#10b981",  // ok
    "#eab308",  // warn
    "#ef4444",  // error
    "#38bdf8",  // info
    "#0b1120",  // bg_sidebar
    "#1e293b",  // surface_hover
    "#334155",  // border_strong
    "#cbd5e1",  // text_secondary
    "#1e1b4b",  // accent_soft
    "#064e3b",  // ok_bg
    "#422006",  // warn_bg
    "#450a0a",  // error_bg
    "#082f49",  // info_bg
    "#a855f7",  // est
    "#3b0764",  // est_bg
    "#fca5a5",  // danger_text
};

constexpr ThemePalette kVelvet = {
    "velvet",
    "Velvet",
    "#131116",  // bg
    "#1c1922",  // bg_raised (@surface)
    "#24202c",  // bg_input (@surface_alt)
    "#2e2938",  // border
    "#f3ece4",  // text
    "#9b8e84",  // text_muted (@muted)
    "#d95d50",  // accent (Warm Rose)
    "#e47266",  // accent_hover
    "#ffffff",  // accent_text
    "#24202c",  // disabled_bg
    "#6b605c",  // disabled_text
    "#1c1922",  // header_section
    "#2e2938",  // header_border
    "#3f1215",  // banner_bg
    "#ef4444",  // banner_border
    "#fca5a5",  // banner_text
    "#10b981",  // ok
    "#f59e0b",  // warn
    "#ef4444",  // error
    "#38bdf8",  // info
    "#17141c",  // bg_sidebar
    "#2d2838",  // surface_hover
    "#433c50",  // border_strong
    "#d4c8be",  // text_secondary
    "#3a1e1d",  // accent_soft
    "#0d3326",  // ok_bg
    "#3d2808",  // warn_bg
    "#3f1215",  // error_bg
    "#102a3d",  // info_bg
    "#c084fc",  // est
    "#2e1745",  // est_bg
    "#fca5a5",  // danger_text
};

constexpr ThemePalette kParchment = {
    "parchment",
    "Parchment",
    "#f6f2ea",  // bg
    "#ffffff",  // bg_raised (@surface)
    "#faf7f2",  // bg_input (@surface_alt)
    "#d8cfc2",  // border
    "#1e1916",  // text
    "#72665b",  // text_muted (@muted)
    "#4f46e5",  // accent (Deep Indigo)
    "#4338ca",  // accent_hover
    "#ffffff",  // accent_text
    "#e7dfd2",  // disabled_bg
    "#9c9084",  // disabled_text
    "#ffffff",  // header_section
    "#d8cfc2",  // header_border
    "#fee2e2",  // banner_bg
    "#dc2626",  // banner_border
    "#991b1b",  // banner_text
    "#047857",  // ok (WCAG AA >= 4.5 on #d1fae5)
    "#b45309",  // warn
    "#dc2626",  // error
    "#0369a1",  // info (WCAG AA >= 4.5 on #e0f2fe)
    "#efe9dd",  // bg_sidebar
    "#ece4d7",  // surface_hover
    "#bfb3a2",  // border_strong
    "#473f38",  // text_secondary
    "#e0e7ff",  // accent_soft
    "#d1fae5",  // ok_bg
    "#fef3c7",  // warn_bg
    "#fee2e2",  // error_bg
    "#e0f2fe",  // info_bg
    "#7c3aed",  // est
    "#ede9fe",  // est_bg
    "#991b1b",  // danger_text
};

std::string ascii_lower_trim(std::string_view s) {
  size_t begin = 0;
  while (begin < s.size() && std::isspace(static_cast<unsigned char>(s[begin]))) ++begin;
  size_t end = s.size();
  while (end > begin && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
  std::string out;
  out.reserve(end - begin);
  for (size_t i = begin; i < end; ++i) {
    out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(s[i]))));
  }
  return out;
}

}  // namespace

bool operator==(const ThemeOptions& lhs, const ThemeOptions& rhs) {
  return lhs.theme_id == rhs.theme_id && lhs.accent_override == rhs.accent_override &&
         lhs.density == rhs.density && std::fabs(lhs.font_scale - rhs.font_scale) < 1e-6;
}

bool operator!=(const ThemeOptions& lhs, const ThemeOptions& rhs) { return !(lhs == rhs); }

std::string normalize_theme_id(std::string_view theme_id) {
  const std::string clean = ascii_lower_trim(theme_id);
  if (clean == "velvet" || clean == "parchment" || clean == "obsidian") return clean;
  return kDefaultThemeId;
}

const ThemePalette& palette_for(std::string_view theme_id) {
  const std::string id = normalize_theme_id(theme_id);
  if (id == "velvet") return kVelvet;
  if (id == "parchment") return kParchment;
  return kObsidian;
}

std::vector<std::string_view> known_theme_ids() { return {"obsidian", "velvet", "parchment"}; }

std::string density_id(UiDensity density) {
  switch (density) {
    case UiDensity::Compact:
      return "compact";
    case UiDensity::Spacious:
      return "spacious";
    case UiDensity::Comfortable:
    default:
      return "comfortable";
  }
}

std::string density_label(UiDensity density) {
  switch (density) {
    case UiDensity::Compact:
      return "Compact";
    case UiDensity::Spacious:
      return "Spacious";
    case UiDensity::Comfortable:
    default:
      return "Comfortable";
  }
}

UiDensity parse_density(std::string_view id) {
  const std::string clean = ascii_lower_trim(id);
  if (clean == "compact") return UiDensity::Compact;
  if (clean == "spacious") return UiDensity::Spacious;
  return UiDensity::Comfortable;
}

DensityMetrics metrics_for_density(UiDensity density) {
  switch (density) {
    case UiDensity::Compact:
      return {/*row_height*/ 26, /*btn_pad_v*/ 4, /*btn_pad_h*/ 9, /*card_pad*/ 10, /*gap*/ 6,
              /*radius*/ 6};
    case UiDensity::Spacious:
      return {/*row_height*/ 42, /*btn_pad_v*/ 9, /*btn_pad_h*/ 16, /*card_pad*/ 18, /*gap*/ 14,
              /*radius*/ 10};
    case UiDensity::Comfortable:
    default:
      return {/*row_height*/ 34, /*btn_pad_v*/ 6, /*btn_pad_h*/ 13, /*card_pad*/ 14, /*gap*/ 10,
              /*radius*/ 8};
  }
}

const std::vector<AccentPreset>& accent_presets() {
  static const std::vector<AccentPreset> kPresets = {
      {"indigo", "Indigo", "#6366f1", "#818cf8", "#1e1b4b", "#e0e7ff"},
      {"cyan", "Cyan", "#38bdf8", "#7dd3fc", "#082f49", "#e0f2fe"},
      {"violet", "Violet", "#a855f7", "#c084fc", "#3b0764", "#f3e8ff"},
      {"emerald", "Emerald", "#10b981", "#34d399", "#064e3b", "#d1fae5"},
      {"amber", "Amber", "#f59e0b", "#fbbf24", "#451a03", "#fef3c7"},
      {"rose", "Rose", "#e11d48", "#fb7185", "#4c0519", "#ffe4e6"},
  };
  return kPresets;
}

bool is_valid_hex_color(std::string_view hex) {
  Rgb unused;
  return parse_hex_rgb(hex, unused);
}

std::string normalize_hex_color(std::string_view hex) {
  std::string clean = ascii_lower_trim(hex);
  if (clean.empty()) return {};
  if (clean.size() == 6) clean.insert(clean.begin(), '#');
  if (!is_valid_hex_color(clean)) return {};
  return clean;
}

ThemeOptions normalize_theme_options(const ThemeOptions& options) {
  ThemeOptions out;
  out.theme_id = normalize_theme_id(options.theme_id);
  out.accent_override = normalize_hex_color(options.accent_override);
  out.density = options.density;
  out.font_scale = std::isfinite(options.font_scale)
                       ? std::clamp(options.font_scale, kThemeMinFontScale, kThemeMaxFontScale)
                       : 1.0;
  return out;
}

std::string stylesheet_for_theme(std::string_view theme_id) {
  return stylesheet_for_theme(theme_id, 1.0);
}

std::string stylesheet_for_theme(std::string_view theme_id, double font_scale) {
  ThemeOptions opts;
  opts.theme_id = std::string(theme_id);
  opts.font_scale = font_scale;
  return stylesheet_for_theme(opts);
}


}  // namespace rp::dashboard
