#pragma once

// Shared dashboard theme tokens, density metrics, accent presets, and QSS.
// One palette per theme id so the shell, Overview, Theme Studio, and all
// screens paint from the same hex values. Qt-free: callers wrap
// stylesheet_for_theme() in QString.

#include <string>
#include <string_view>
#include <vector>

namespace rp::dashboard {

inline constexpr const char* kDefaultThemeId = "obsidian";
inline constexpr double kThemeMinFontScale = 0.85;
inline constexpr double kThemeMaxFontScale = 1.50;

enum class UiDensity {
  Compact,
  Comfortable,
  Spacious,
};

struct DensityMetrics {
  int row_height;
  int btn_pad_v;
  int btn_pad_h;
  int card_pad;
  int gap;
  int radius;
};

struct AccentPreset {
  const char* id;
  const char* label;
  const char* hex;
  const char* hover_hex;
  const char* soft_dark_hex;
  const char* soft_light_hex;
};

struct ThemeOptions {
  std::string theme_id = kDefaultThemeId;
  std::string accent_override;  // empty = base theme default, else "#rrggbb"
  UiDensity density = UiDensity::Comfortable;
  double font_scale = 1.0;      // clamped to [0.85, 1.50]
};

bool operator==(const ThemeOptions& lhs, const ThemeOptions& rhs);
bool operator!=(const ThemeOptions& lhs, const ThemeOptions& rhs);

struct ThemePalette {
  const char* id;
  const char* label;
  const char* bg;
  const char* bg_raised;
  const char* bg_input;
  const char* border;
  const char* text;
  const char* text_muted;
  const char* accent;
  const char* accent_hover;
  const char* accent_text;
  const char* disabled_bg;
  const char* disabled_text;
  const char* header_section;
  const char* header_border;
  const char* banner_bg;
  const char* banner_border;
  const char* banner_text;
  const char* ok;
  const char* warn;
  const char* error;
  const char* info;
  // Extended Phase 2/3 semantic tokens.
  const char* bg_sidebar;
  const char* surface_hover;
  const char* border_strong;
  const char* text_secondary;
  const char* accent_soft;
  const char* ok_bg;
  const char* warn_bg;
  const char* error_bg;
  const char* info_bg;
  const char* est;
  const char* est_bg;
  const char* danger_text;
};

// "obsidian" (default deep-slate dark), "velvet" (rebuilt warm dark),
// "parchment" (rebuilt light).
const ThemePalette& palette_for(std::string_view theme_id);
std::string normalize_theme_id(std::string_view theme_id);
std::vector<std::string_view> known_theme_ids();

// UI density helpers.
std::string density_id(UiDensity density);
std::string density_label(UiDensity density);
UiDensity parse_density(std::string_view id);
DensityMetrics metrics_for_density(UiDensity density);

// Accent colour presets and hex validation/normalization.
const std::vector<AccentPreset>& accent_presets();
bool is_valid_hex_color(std::string_view hex);
std::string normalize_hex_color(std::string_view hex);

// Normalize ThemeOptions (valid theme_id, valid or empty accent_override,
// clamped finite font_scale).
ThemeOptions normalize_theme_options(const ThemeOptions& options);

// Full-application Qt Style Sheet using the palette above.
// Supports semantic button roles (default -> Secondary; role="primary",
// role="ghost", role="danger"), cards (card="true"), provenance badges
// (provenance="measured|estimated|unknown"), status pills (pillTone="..."),
// accent overrides, UI density, and font scaling clamped to [0.85, 1.50].
// Existing widget object names (statCard, pipelineRow, mutedLabel, taskTray*,
// headerBar, headerNavBtn, offlineBanner, persistentStatusBar, statusPill,
// toastOverlay, screen_status_strip, serverHostWarning) are preserved.
std::string stylesheet_for_theme(std::string_view theme_id);
std::string stylesheet_for_theme(std::string_view theme_id, double font_scale);
std::string stylesheet_for_theme(const ThemeOptions& options);

}  // namespace rp::dashboard
