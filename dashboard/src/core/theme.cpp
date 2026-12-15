#include "core/theme.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace rp::dashboard {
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

struct Rgb {
  int r = 0;
  int g = 0;
  int b = 0;
};

int hex_digit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
  if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
  return -1;
}

bool parse_hex_rgb(std::string_view hex, Rgb& out) {
  if (hex.size() != 7 || hex[0] != '#') return false;
  int d[6];
  for (size_t i = 0; i < 6; ++i) {
    d[i] = hex_digit(hex[i + 1]);
    if (d[i] < 0) return false;
  }
  out.r = d[0] * 16 + d[1];
  out.g = d[2] * 16 + d[3];
  out.b = d[4] * 16 + d[5];
  return true;
}

std::string format_hex_rgb(Rgb c) {
  char buf[8];
  std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", std::clamp(c.r, 0, 255),
                std::clamp(c.g, 0, 255), std::clamp(c.b, 0, 255));
  return std::string(buf);
}

Rgb blend_rgb(Rgb a, Rgb b, double t_b) {
  const double t = std::clamp(t_b, 0.0, 1.0);
  return {
      static_cast<int>(std::llround(a.r * (1.0 - t) + b.r * t)),
      static_cast<int>(std::llround(a.g * (1.0 - t) + b.g * t)),
      static_cast<int>(std::llround(a.b * (1.0 - t) + b.b * t)),
  };
}

double relative_luminance(Rgb c) {
  auto chan = [](int v) {
    const double s = static_cast<double>(v) / 255.0;
    return s <= 0.03928 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4);
  };
  return 0.2126 * chan(c.r) + 0.7152 * chan(c.g) + 0.0722 * chan(c.b);
}

std::string replace_all(std::string haystack, std::string_view needle, std::string_view with) {
  size_t pos = 0;
  while ((pos = haystack.find(needle, pos)) != std::string::npos) {
    haystack.replace(pos, needle.size(), with);
    pos += with.size();
  }
  return haystack;
}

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

std::string stylesheet_for_theme(const ThemeOptions& raw_options) {
  const ThemeOptions opts = normalize_theme_options(raw_options);
  const ThemePalette& p = palette_for(opts.theme_id);
  const bool is_light = (opts.theme_id == "parchment");
  const DensityMetrics dm = metrics_for_density(opts.density);
  const double scale = opts.font_scale;

  auto px = [scale](int base) {
    return std::to_string(std::max(8, static_cast<int>(std::llround(base * scale)))) + "px";
  };
  auto raw_px = [](int v) { return std::to_string(v) + "px"; };

  // Resolve effective accent tokens (base theme default or override).
  std::string accent = p.accent;
  std::string accent_hover = p.accent_hover;
  std::string accent_soft = p.accent_soft;
  std::string accent_text = p.accent_text;

  if (!opts.accent_override.empty()) {
    accent = opts.accent_override;
    bool matched_preset = false;
    for (const auto& preset : accent_presets()) {
      if (accent == preset.hex) {
        accent_hover = preset.hover_hex;
        accent_soft = is_light ? preset.soft_light_hex : preset.soft_dark_hex;
        matched_preset = true;
        break;
      }
    }
    Rgb accent_rgb{};
    if (parse_hex_rgb(accent, accent_rgb)) {
      if (!matched_preset) {
        Rgb bg_rgb{};
        parse_hex_rgb(p.bg, bg_rgb);
        accent_hover = is_light ? format_hex_rgb(blend_rgb(accent_rgb, {0, 0, 0}, 0.16))
                                : format_hex_rgb(blend_rgb(accent_rgb, {255, 255, 255}, 0.20));
        accent_soft = is_light ? format_hex_rgb(blend_rgb({255, 255, 255}, accent_rgb, 0.15))
                               : format_hex_rgb(blend_rgb(bg_rgb, accent_rgb, 0.22));
      }
      // Choose high-contrast foreground for bright custom/preset accents.
      accent_text = (relative_luminance(accent_rgb) > 0.36) ? "#090e1a" : "#ffffff";
    }
  }

  const std::string btn_pad = raw_px(dm.btn_pad_v) + " " + raw_px(dm.btn_pad_h);
  const std::string input_pad = raw_px(std::max(3, dm.btn_pad_v - 1)) + " " +
                                raw_px(std::max(6, dm.btn_pad_h - 3));
  const std::string card_pad = raw_px(dm.card_pad);
  const std::string row_height = raw_px(dm.row_height);
  const std::string radius_sm = raw_px(std::max(4, dm.radius - 2));
  const std::string radius_md = raw_px(dm.radius);
  const std::string danger_hover_text = "#ffffff";

  // Placeholders are @token so they never collide with QSS braces.
  const char* tmpl = R"(
      QMainWindow, QWidget { background: @bg; color: @text; font-size: @fs_base; }
      QStackedWidget, QScrollArea, QAbstractScrollArea { background: @bg; border: none; }
      QTreeWidget, QLineEdit, QComboBox, QPlainTextEdit, QListWidget, QTableWidget, QSpinBox,
      QTextEdit {
        background: @surface_alt; border: 1px solid @border_strong; padding: @input_pad;
        border-radius: @radius_sm; color: @text;
        selection-background-color: @accent_soft; selection-color: @text;
      }
      QTreeWidget:focus, QLineEdit:focus, QComboBox:focus, QPlainTextEdit:focus,
      QListWidget:focus, QTableWidget:focus, QSpinBox:focus, QTextEdit:focus {
        border: 2px solid @accent;
      }
      QHeaderView::section {
        background: @section; color: @text_secondary; border: 1px solid @border;
        padding: 5px 8px; font-weight: bold;
      }
      QGroupBox {
        border: 1px solid @border; border-radius: @radius_md; margin-top: 12px;
        padding: @card_pad; font-weight: bold; color: @text; background: @surface;
      }
      QGroupBox::title {
        subcontrol-origin: margin; left: 10px; padding: 0 6px; color: @text_secondary;
      }

      /* References cards use the active palette, including live accent changes. */
      QPushButton#libraryCard, QPushButton#libraryThumbnail {
        padding: 0; border: 2px solid @border; background: @surface;
      }
      QPushButton#libraryCard:checked, QPushButton#libraryThumbnail:checked,
      QPushButton#libraryCard:focus, QPushButton#libraryThumbnail:focus,
      QPushButton#libraryCard:hover, QPushButton#libraryThumbnail:hover {
        border: 2px solid @accent; background: @accent_soft;
      }
      QLabel#libraryName, QLabel#libraryHeading { background: transparent; font-weight: bold; }
      QLabel#libraryStats { color: @muted; }
      QLabel#libraryCover, QLabel[libraryImage="true"] {
        background: @surface_alt; border: 1px solid @border; border-radius: @radius_sm; color: @muted;
      }
      QLabel#libraryBadge, QLabel#libraryTag {
        background: @section; color: @text; border-radius: @radius_sm; font-size: @fs_caption;
      }
      QLabel#libraryTag, QPushButton#libraryReferences { padding: 1px 6px; }

      /* Semantic cards */
      QFrame[card="true"] {
        background: @surface; border: 1px solid @border; border-radius: 10px;
        padding: @card_pad;
      }

      /* Semantic buttons: default QPushButton is neutral Secondary */
      QPushButton {
        background: @surface_alt; color: @text; border: 1px solid @border_strong;
        padding: @btn_pad; border-radius: @radius_sm; font-weight: 600;
      }
      QPushButton:hover {
        background: @surface_hover; border: 1px solid @accent; color: @text;
      }
      QPushButton:pressed { background: @bg; }
      QPushButton:disabled {
        background: @disabled_bg; color: @disabled_text; border: 1px solid @border;
      }
      QPushButton:focus { border: 2px solid @accent; }

      QPushButton[role="secondary"] {
        background: @surface_alt; color: @text; border: 1px solid @border_strong;
      }
      QPushButton[role="secondary"]:hover {
        background: @surface_hover; border: 1px solid @accent; color: @text;
      }
      QPushButton[role="secondary"]:focus { border: 2px solid @accent; }

      QPushButton[role="primary"] {
        background: @accent; color: @accent_text; border: 1px solid @accent;
      }
      QPushButton[role="primary"]:hover {
        background: @accent_hover; border: 1px solid @accent_hover; color: @accent_text;
      }
      QPushButton[role="primary"]:focus {
        border: 2px solid @text;
      }
      QPushButton[role="primary"]:disabled {
        background: @disabled_bg; color: @disabled_text; border: 1px solid @border;
      }

      QPushButton[role="ghost"] {
        background: transparent; color: @text_secondary; border: 1px solid transparent;
      }
      QPushButton[role="ghost"]:hover {
        background: @surface_hover; color: @text; border: 1px solid @border;
      }
      QPushButton[role="ghost"]:focus {
        border: 2px solid @accent; color: @text;
      }
      QPushButton[role="ghost"]:disabled {
        background: transparent; color: @disabled_text; border: 1px solid transparent;
      }

      QPushButton[role="danger"] {
        background: @error_bg; color: @danger_text; border: 1px solid @error;
      }
      QPushButton[role="danger"]:hover {
        background: @error; color: @danger_hover_text; border: 1px solid @error;
      }
      QPushButton[role="danger"]:focus {
        border: 2px solid @accent;
      }
      QPushButton[role="danger"]:disabled {
        background: @disabled_bg; color: @disabled_text; border: 1px solid @border;
      }

      QPushButton#inspectorDrawerClose {
        padding: 0px; font-weight: 700;
      }
      QPushButton#inspectorDrawerClose:focus {
        border: 2px solid @accent;
      }

      /* Theme Studio controls */
      QPushButton#themeCard {
        background: @surface_alt; color: @text; border: 1px solid @border_strong;
        border-radius: @radius_md; padding: 6px 6px; text-align: left; font-weight: 600;
      }
      QPushButton#themeCard:hover {
        background: @surface_hover; border: 1px solid @accent;
      }
      QPushButton#themeCard:focus {
        border: 2px solid @accent;
      }
      QPushButton#themeCard[selected="true"] {
        background: @accent_soft; border: 2px solid @accent; color: @text;
      }
      QPushButton#densityBtn {
        background: @surface_alt; color: @text_secondary; border: 1px solid @border_strong;
        border-radius: @radius_sm; padding: 5px 10px; font-weight: 600;
      }
      QPushButton#densityBtn:hover {
        background: @surface_hover; border: 1px solid @accent; color: @text;
      }
      QPushButton#densityBtn:focus {
        border: 2px solid @accent; color: @text;
      }
      QPushButton#densityBtn[selected="true"] {
        background: @accent_soft; color: @text; border: 1px solid @accent;
      }
      QPushButton#accentSwatch {
        background: @surface_alt; color: @text; border: 1px solid @border_strong;
        border-radius: @radius_sm; padding: 5px 8px; font-weight: 600;
      }
      QPushButton#accentSwatch:hover {
        background: @surface_hover; border: 1px solid @accent;
      }
      QPushButton#accentSwatch:focus {
        border: 2px solid @accent;
      }
      QPushButton#accentSwatch[selected="true"] {
        background: @accent_soft; border: 2px solid @accent; color: @text;
      }

      /* Provenance badges */
      QLabel[provenance="measured"] {
        background: @info_bg; color: @info; border: 1px solid @info;
        border-radius: 9px; padding: 2px 8px; font-size: @fs_sub; font-weight: 700;
      }
      QLabel[provenance="estimated"] {
        background: @est_bg; color: @est; border: 1px solid @est;
        border-radius: 9px; padding: 2px 8px; font-size: @fs_sub; font-weight: 700;
      }
      QLabel[provenance="unknown"] {
        background: @surface_alt; color: @muted; border: 1px solid @border_strong;
        border-radius: 9px; padding: 2px 8px; font-size: @fs_sub; font-weight: 700;
      }

      /* Header bar & navigation */
      QFrame#headerBar { border-bottom: 1px solid @header_border; background: @surface; }
      QFrame#headerBar QPushButton { padding: 4px 9px; }
      QPushButton#headerNavBtn, QFrame#headerBar QPushButton#headerNavBtn {
        background: @surface_alt; color: @text; border: 1px solid @border_strong;
        border-radius: @radius_sm; padding: 4px 6px; font-weight: 600;
      }
      QPushButton#headerNavBtn:hover, QFrame#headerBar QPushButton#headerNavBtn:hover {
        background: @surface_hover; border: 1px solid @accent; color: @text;
      }
      QPushButton#headerNavBtn:focus, QFrame#headerBar QPushButton#headerNavBtn:focus {
        border: 2px solid @accent; color: @text;
      }
      QPushButton#headerNavBtn:disabled, QFrame#headerBar QPushButton#headerNavBtn:disabled {
        background: @bg; color: @disabled_text; border: 1px solid @border;
      }
      QFrame#offlineBanner {
        background: @banner_bg; border-bottom: 1px solid @banner_border;
      }
      QFrame#offlineBanner QLabel { background: transparent; color: @banner_text; font-weight: bold; }
      QLabel#mutedLabel { background: transparent; border: none; color: @muted; }
      QLabel#statValue {
        background: transparent; border: none; color: @text; font-size: @fs_stat_val; font-weight: bold;
      }
      QLabel#statCaption { background: transparent; border: none; color: @muted; font-size: @fs_caption; }
      QLabel#statSub { background: transparent; border: none; color: @muted; font-size: @fs_sub; }
      QPushButton#statCard {
        background: @surface; color: @text; border: 1px solid @border; border-radius: @radius_md;
        padding: 0px; text-align: left; font-weight: normal;
      }
      QPushButton#statCard:hover { background: @surface_hover; border: 1px solid @accent; color: @text; }
      QPushButton#statCard:focus { border: 2px solid @accent; color: @text; }
      QFrame#pipelineRow {
        background: @surface_alt; border: 1px solid @border; border-radius: @radius_sm;
      }
      QFrame#taskTray {
        background: @surface; border: 1px solid @border; border-radius: @radius_md;
      }
      QFrame#taskTray QScrollArea, QWidget#taskTrayViewport,
      QWidget#taskTrayBody, QWidget#taskTrayTitleBar {
        background: transparent; border: none;
      }
      QPushButton#taskTrayHeader, QFrame#headerBar QPushButton#taskTrayHeader {
        background: @surface_alt; color: @text; border: 1px solid @border_strong;
        border-radius: @radius_sm; text-align: left; font-weight: 600; padding: 4px 10px;
      }
      QPushButton#taskTrayHeader:hover, QFrame#headerBar QPushButton#taskTrayHeader:hover {
        background: @surface_hover; border: 1px solid @accent; color: @text;
      }
      QPushButton#taskTrayHeader:focus, QFrame#headerBar QPushButton#taskTrayHeader:focus {
        border: 2px solid @accent; color: @text;
      }
      QLabel#taskTrayTitle {
        background: transparent; border: none; color: @text;
        font-weight: bold; font-size: @fs_base; padding: 2px 4px;
      }
      QPushButton#taskTrayClose {
        background: transparent; color: @muted; border: 1px solid transparent;
        border-radius: @radius_sm; padding: 1px 5px; font-weight: bold;
      }
      QPushButton#taskTrayClose:hover {
        background: @surface_hover; color: @text; border: 1px solid @border;
      }
      QFrame#taskTrayRow {
        background: @surface_alt; border: 1px solid @border; border-radius: @radius_sm;
      }
      QFrame#taskTrayRow:hover {
        border: 1px solid @accent;
      }
      QFrame#taskTrayRow QLabel {
        background: transparent; border: none; color: @text;
      }
      QLabel#taskTraySection {
        background: transparent; border: none; color: @muted;
        font-size: @fs_caption; font-weight: bold; padding-top: 4px;
      }
      QLabel#taskTrayMeta, QFrame#taskTrayRow QLabel#taskTrayMeta {
        background: transparent; border: none; color: @muted; font-size: @fs_caption;
      }
      QPushButton#taskTrayFooter {
        background: @surface_alt; color: @accent; border: 1px solid @border_strong;
        border-radius: @radius_sm; padding: 5px 10px; font-weight: 600;
      }
      QPushButton#taskTrayFooter:hover {
        background: @accent; color: @accent_text; border: 1px solid @accent;
      }
      QFrame#screen_status_strip {
        background: @surface; border: 1px solid @border; border-radius: @radius_sm;
      }
      QFrame#screen_status_strip[statusState="loading"] {
        background: @surface; border: 1px solid @info;
      }
      QFrame#screen_status_strip[statusState="empty"] {
        background: @surface_alt; border: 1px solid @border;
      }
      QFrame#screen_status_strip[statusState="error"] {
        background: @banner_bg; border: 1px solid @error;
      }
      QFrame#screen_status_strip QLabel {
        background: transparent; border: none; color: @text;
      }
      QFrame#screen_status_strip[statusState="error"] QLabel {
        color: @banner_text;
      }
      QFrame#persistentStatusBar {
        background: @surface; border-top: 1px solid @border;
      }
      QFrame#persistentStatusBar QLabel {
        background: transparent; color: @muted; font-size: @fs_caption;
      }
      QPushButton#statusPill {
        background: @surface_alt; color: @text; border: 1px solid @border_strong;
        border-radius: 10px; padding: 2px 9px; font-size: @fs_caption; font-weight: 600;
      }
      QPushButton#statusPill:hover { border: 1px solid @accent; background: @surface_hover; }
      QPushButton#statusPill:focus { border: 2px solid @accent; }
      QPushButton#statusPill[pillTone="ok"], QLabel[pillTone="ok"] {
        background: @ok_bg; border: 1px solid @ok; color: @ok;
        border-radius: 10px; padding: 2px 9px; font-size: @fs_caption; font-weight: 600;
      }
      QPushButton#statusPill[pillTone="warn"], QLabel[pillTone="warn"] {
        background: @warn_bg; border: 1px solid @warn; color: @warn;
        border-radius: 10px; padding: 2px 9px; font-size: @fs_caption; font-weight: 600;
      }
      QPushButton#statusPill[pillTone="error"], QLabel[pillTone="error"] {
        background: @error_bg; border: 1px solid @error; color: @error;
        border-radius: 10px; padding: 2px 9px; font-size: @fs_caption; font-weight: 600;
      }
      QPushButton#statusPill[pillTone="info"], QLabel[pillTone="info"] {
        background: @info_bg; border: 1px solid @info; color: @info;
        border-radius: 10px; padding: 2px 9px; font-size: @fs_caption; font-weight: 600;
      }
      QPushButton#statusPill[pillTone="muted"], QLabel[pillTone="muted"] {
        background: @surface_alt; border: 1px solid @border_strong; color: @muted;
        border-radius: 10px; padding: 2px 9px; font-size: @fs_caption; font-weight: 600;
      }
      QLabel#serverHostWarning {
        border: 1px solid @warn; border-radius: @radius_sm; color: @warn;
        background: @warn_bg; padding: 6px 8px;
      }
      QFrame#toastOverlay {
        background: @surface; border: 1px solid @border; border-radius: @radius_md;
      }
      QFrame#toastOverlay[toastSeverity="ok"] { border: 1px solid @ok; }
      QFrame#toastOverlay[toastSeverity="error"] { background: @banner_bg; border: 1px solid @error; }
      QFrame#toastOverlay QLabel { background: transparent; border: none; color: @text; }
      QFrame#toastOverlay[toastSeverity="error"] QLabel { color: @banner_text; }
      QPushButton#toastCloseBtn { padding: 2px 0px; font-weight: 700; }
      QProgressBar {
        background: @surface_alt; border: 1px solid @border; border-radius: 3px; color: @text;
        text-align: center;
      }
      QProgressBar::chunk { background: @accent; border-radius: 2px; }
      QTabBar { background: @bg; }
      QTabBar::tab {
        background: transparent; color: @muted; border: 1px solid transparent;
        border-bottom: 2px solid transparent; border-radius: @radius_sm;
        padding: @btn_pad; margin-right: 2px; font-weight: 600;
      }
      QTabBar::tab:hover { background: @surface_alt; color: @text; }
      QTabBar::tab:selected {
        background: @surface_hover; color: @text; border-bottom: 2px solid @accent;
      }
      QTabBar::tab:focus { border: 1px solid @accent; }
      QTabWidget::pane { border: 1px solid @border; background: @bg; border-radius: @radius_sm; }
      QStatusBar, QStatusBar QLabel { background: @bg; color: @muted; }
      QSplitter::handle { background: @border; width: 3px; height: 3px; }
      QSplitter::handle:hover { background: @accent; }
      QTreeWidget::item, QListWidget::item, QTableWidget::item {
        min-height: @row_height;
      }
      QTreeWidget::item:selected, QListWidget::item:selected, QTableWidget::item:selected {
        background: @accent_soft; color: @text;
      }
      QTreeWidget::item:hover, QListWidget::item:hover { background: @surface_hover; }
      QMenu { background: @surface; color: @text; border: 1px solid @border_strong; }
      QMenu::item:selected { background: @accent_soft; color: @text; }
      QToolTip { background: @surface; color: @text; border: 1px solid @border_strong; }
      QScrollBar:vertical { background: @bg; width: 10px; margin: 0; }
      QScrollBar::handle:vertical { background: @border_strong; min-height: 24px; border-radius: 4px; }
      QScrollBar:horizontal { background: @bg; height: 10px; margin: 0; }
      QScrollBar::handle:horizontal { background: @border_strong; min-width: 24px; border-radius: 4px; }
      QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
      QCheckBox { background: transparent; spacing: 6px; }
      QCheckBox::indicator {
        width: 14px; height: 14px; border: 1px solid @muted;
        border-radius: 3px; background: @surface_alt;
      }
      QCheckBox::indicator:hover, QCheckBox::indicator:focus { border: 1px solid @accent; }
      QCheckBox::indicator:checked { background: @accent; border: 1px solid @accent; }
      QCheckBox::indicator:disabled { background: @disabled_bg; border: 1px solid @disabled_text; }
      QCheckBox::indicator:checked:disabled { background: @disabled_text; }
      QComboBox QAbstractItemView {
        background: @surface_alt; color: @text; border: 1px solid @border_strong;
        selection-background-color: @accent_soft; selection-color: @text;
      }
      QSlider::groove:horizontal {
        height: 4px; background: @border_strong; border-radius: 2px;
      }
      QSlider::sub-page:horizontal {
        background: @accent; border-radius: 2px;
      }
      QSlider::handle:horizontal {
        background: @accent; border: 2px solid @surface; width: 14px; height: 14px;
        margin: -6px 0; border-radius: 8px;
      }
      QSlider::handle:horizontal:hover { background: @accent_hover; }
    )";

  std::string out = tmpl;
  // Longer tokens first so shorter prefixes cannot eat longer token names.
  out = replace_all(out, "@danger_hover_text", danger_hover_text);
  out = replace_all(out, "@danger_text", p.danger_text);
  out = replace_all(out, "@fs_stat_val", px(22));
  out = replace_all(out, "@fs_caption", px(11));
  out = replace_all(out, "@fs_sub", px(10));
  out = replace_all(out, "@fs_base", px(13));
  out = replace_all(out, "@row_height", row_height);
  out = replace_all(out, "@input_pad", input_pad);
  out = replace_all(out, "@card_pad", card_pad);
  out = replace_all(out, "@btn_pad", btn_pad);
  out = replace_all(out, "@radius_sm", radius_sm);
  out = replace_all(out, "@radius_md", radius_md);
  out = replace_all(out, "@accent_hover", accent_hover);
  out = replace_all(out, "@accent_soft", accent_soft);
  out = replace_all(out, "@accent_text", accent_text);
  out = replace_all(out, "@accent", accent);
  out = replace_all(out, "@disabled_bg", p.disabled_bg);
  out = replace_all(out, "@disabled_text", p.disabled_text);
  out = replace_all(out, "@header_border", p.header_border);
  out = replace_all(out, "@banner_bg", p.banner_bg);
  out = replace_all(out, "@banner_border", p.banner_border);
  out = replace_all(out, "@banner_text", p.banner_text);
  out = replace_all(out, "@surface_hover", p.surface_hover);
  out = replace_all(out, "@surface_alt", p.bg_input);
  out = replace_all(out, "@surface", p.bg_raised);
  out = replace_all(out, "@border_strong", p.border_strong);
  out = replace_all(out, "@border", p.border);
  out = replace_all(out, "@text_secondary", p.text_secondary);
  out = replace_all(out, "@text", p.text);
  out = replace_all(out, "@bg_sidebar", p.bg_sidebar);
  out = replace_all(out, "@bg", p.bg);
  out = replace_all(out, "@raised", p.bg_raised);
  out = replace_all(out, "@input", p.bg_input);
  out = replace_all(out, "@section", p.header_section);
  out = replace_all(out, "@muted", p.text_muted);
  out = replace_all(out, "@ok_bg", p.ok_bg);
  out = replace_all(out, "@ok", p.ok);
  out = replace_all(out, "@warn_bg", p.warn_bg);
  out = replace_all(out, "@warn", p.warn);
  out = replace_all(out, "@error_bg", p.error_bg);
  out = replace_all(out, "@error", p.error);
  out = replace_all(out, "@info_bg", p.info_bg);
  out = replace_all(out, "@info", p.info);
  out = replace_all(out, "@est_bg", p.est_bg);
  out = replace_all(out, "@est", p.est);
  (void)p.label;
  return out;
}

}  // namespace rp::dashboard
