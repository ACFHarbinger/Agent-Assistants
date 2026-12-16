#include "core/theme.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

#include "core/agent_colors.hpp"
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

bool same_layer(const BackgroundLayer& lhs, const BackgroundLayer& rhs) {
  return lhs.path == rhs.path && lhs.fit == rhs.fit && lhs.opacity == rhs.opacity &&
         lhs.dim == rhs.dim;
}

bool same_background(const BackgroundOptions& lhs, const BackgroundOptions& rhs) {
  if (lhs.enabled != rhs.enabled || lhs.surface_opacity != rhs.surface_opacity ||
      lhs.per_theme != rhs.per_theme || !same_layer(lhs.global, rhs.global) ||
      lhs.by_theme.size() != rhs.by_theme.size()) {
    return false;
  }
  for (const auto& [theme, layer] : lhs.by_theme) {
    const auto other = rhs.by_theme.find(theme);
    if (other == rhs.by_theme.end() || !same_layer(layer, other->second)) return false;
  }
  return true;
}

BackgroundLayer normalize_layer(const BackgroundLayer& layer) {
  BackgroundLayer out = layer;
  if (!is_valid_background_path(out.path)) out.path.clear();
  out.opacity = std::clamp(out.opacity, 10, 100);
  out.dim = std::clamp(out.dim, 0, 90);
  return out;
}

}  // namespace

bool operator==(const ThemeOptions& lhs, const ThemeOptions& rhs) {
  return lhs.theme_id == rhs.theme_id && lhs.accent_override == rhs.accent_override &&
         lhs.density == rhs.density && std::fabs(lhs.font_scale - rhs.font_scale) < 1e-6 &&
         lhs.colors == rhs.colors && lhs.corner_radius == rhs.corner_radius &&
         lhs.font_family == rhs.font_family && same_background(lhs.background, rhs.background);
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
  for (const auto& [theme, tokens] : options.colors) {
    const std::string id = ascii_lower_trim(theme);
    if (id != "obsidian" && id != "velvet" && id != "parchment") continue;
    for (const auto& [token, hex] : tokens) {
      const std::string clean = normalize_hex_color(hex);
      if (is_color_token(token) && !clean.empty()) out.colors[id][token] = clean;
    }
  }
  out.corner_radius = is_corner_radius_choice(options.corner_radius) ? options.corner_radius : -1;
  out.font_family = is_valid_font_family(options.font_family) ? options.font_family : std::string();
  while (!out.font_family.empty() && out.font_family.back() == ' ') out.font_family.pop_back();
  while (!out.font_family.empty() && out.font_family.front() == ' ') out.font_family.erase(0, 1);
  out.background.enabled = options.background.enabled;
  out.background.surface_opacity = std::clamp(options.background.surface_opacity, 60, 100);
  out.background.per_theme = options.background.per_theme;
  out.background.global = normalize_layer(options.background.global);
  for (std::string_view theme : known_theme_ids()) {
    const auto it = options.background.by_theme.find(std::string(theme));
    out.background.by_theme[std::string(theme)] =
        normalize_layer(it == options.background.by_theme.end() ? BackgroundLayer{} : it->second);
  }
  return out;
}

const std::vector<ColorToken>& color_tokens() {
  static const std::vector<ColorToken> kTokens = {
      {"accent", "Accent", "Accent"},
      {"accent_hover", "Accent hover", "Accent"},
      {"accent_text", "Text on accent", "Accent"},
      {"button_bg", "Button", "Buttons"},
      {"button_text", "Button text", "Buttons"},
      {"button_hover", "Button hover", "Buttons"},
      {"button_pressed", "Button pressed", "Buttons"},
      {"window_bg", "Window", "Surfaces"},
      {"sidebar_bg", "Sidebar", "Surfaces"},
      {"surface", "Cards and panels", "Surfaces"},
      {"surface_alt", "Inputs", "Surfaces"},
      {"surface_hover", "Hover", "Surfaces"},
      {"text", "Text", "Text"},
      {"text_secondary", "Secondary text", "Text"},
      {"text_muted", "Muted text", "Text"},
      {"border", "Border", "Borders"},
      {"border_strong", "Strong border", "Borders"},
      {"selection_bg", "Selection", "Selection and focus"},
      {"selection_text", "Selected text", "Selection and focus"},
      {"focus_ring", "Focus ring", "Selection and focus"},
  };
  return kTokens;
}

bool is_color_token(std::string_view id) {
  for (const auto& token : color_tokens()) {
    if (id == token.id) return true;
  }
  return false;
}

std::string background_fit_id(BackgroundFit fit) {
  switch (fit) {
    case BackgroundFit::Fit: return "fit";
    case BackgroundFit::Stretch: return "stretch";
    case BackgroundFit::Tile: return "tile";
    case BackgroundFit::Center: return "center";
    case BackgroundFit::Fill:
    default: return "fill";
  }
}

BackgroundFit parse_background_fit(std::string_view id) {
  const std::string clean = ascii_lower_trim(id);
  if (clean == "fit") return BackgroundFit::Fit;
  if (clean == "stretch") return BackgroundFit::Stretch;
  if (clean == "tile") return BackgroundFit::Tile;
  if (clean == "center") return BackgroundFit::Center;
  return BackgroundFit::Fill;
}

bool is_background_fit_id(std::string_view id) {
  return id == "fill" || id == "fit" || id == "stretch" || id == "tile" || id == "center";
}

BackgroundLayer effective_background(const ThemeOptions& options) {
  if (options.background.per_theme) {
    const auto it = options.background.by_theme.find(normalize_theme_id(options.theme_id));
    return it == options.background.by_theme.end() ? BackgroundLayer{} : it->second;
  }
  return options.background.global;
}

bool background_requested(const ThemeOptions& options) {
  return options.background.enabled && !effective_background(options).path.empty();
}

bool is_valid_font_family(std::string_view family) {
  if (family.size() > 128) return false;
  return std::all_of(family.begin(), family.end(), [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == ' ' || c == '_' || c == '.' || c == ',' || c == '\'' || c == '-';
  });
}

bool is_valid_background_path(std::string_view path) {
  if (path.empty()) return true;
  if (path.size() > 4096 || path.front() != '/') return false;
  if (path.find("://") != std::string_view::npos) return false;
  return std::none_of(path.begin(), path.end(), [](char c) {
    const auto u = static_cast<unsigned char>(c);
    return u < 0x20 || u == 0x7f;
  });
}

bool is_corner_radius_choice(int radius) {
  for (const int choice : kCornerRadiusChoices) {
    if (choice == radius) return true;
  }
  return false;
}

std::vector<ContrastCheck> contrast_checks(const ThemeOptions& options) {
  const auto palette = resolved_palette(options);
  struct Pair {
    const char* fg;
    const char* bg;
    const char* fg_template;
    const char* bg_template;
    bool must_read;
  };
  static const Pair kPairs[] = {
      {"text", "window_bg", "text", "bg", true},
      {"text", "surface", "text", "surface", true},
      {"text", "surface_alt", "text", "surface_alt", false},
      {"text", "sidebar_bg", "text", "bg_sidebar", false},
      {"text_secondary", "surface", "text_secondary", "surface", false},
      {"text_muted", "window_bg", "muted", "bg", false},
      {"button_text", "button_bg", "button_text", "button_bg", true},
      {"button_text", "button_hover", "button_text", "button_hover", false},
      {"accent_text", "accent", "accent_text", "accent", false},
      {"selection_text", "selection_bg", "selection_text", "selection_bg", false},
  };
  std::vector<ContrastCheck> out;
  for (const auto& pair : kPairs) {
    ContrastCheck check;
    check.foreground = pair.fg;
    check.background = pair.bg;
    check.ratio = contrast_ratio(palette.at(pair.fg_template), palette.at(pair.bg_template));
    check.blocking = pair.must_read && check.ratio < kContrastFloor;
    out.push_back(check);
  }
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
