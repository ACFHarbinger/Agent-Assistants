#pragma once

// Shared dashboard theme tokens, density metrics, accent presets, and QSS.
// One palette per theme id so the shell, Overview, Theme Studio, and all
// screens paint from the same hex values. Qt-free: callers wrap
// stylesheet_for_theme() in QString.

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace rp::dashboard {

// The same default as the ui.theme preference row, so a reset from any editor agrees.
inline constexpr const char* kDefaultThemeId = "velvet";
inline constexpr double kThemeMinFontScale = 0.85;
inline constexpr double kThemeMaxFontScale = 2.00;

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

// How a background image covers the window.
enum class BackgroundFit {
  Fill,     // scale to cover, crop at the centre
  Fit,      // scale to fit, letterbox on the window colour
  Stretch,  // ignore the aspect ratio
  Tile,     // repeat at one image pixel per device-independent pixel
  Center,   // no scaling, centred
};

// One background image setting set: the global one, or one theme's.
struct BackgroundLayer {
  std::string path;  // absolute local path; never copied
  BackgroundFit fit = BackgroundFit::Fill;
  int opacity = 100;  // 10..100
  int dim = 35;       // 0..90: a window-coloured veil over the image
};

struct BackgroundOptions {
  bool enabled = false;
  BackgroundLayer global;
  int surface_opacity = 100;  // 60..100: cards and inputs over the image
  bool per_theme = false;     // use by_theme[theme] instead of global
  std::map<std::string, BackgroundLayer> by_theme;
};

struct ThemeOptions {
  std::string theme_id = kDefaultThemeId;
  std::string accent_override;  // empty = base theme default, else "#rrggbb"
  UiDensity density = UiDensity::Comfortable;
  double font_scale = 1.0;      // clamped to [0.85, 2.00]
  // Per theme: token id (see color_tokens()) -> "#rrggbb". Missing = the theme palette.
  std::map<std::string, std::map<std::string, std::string>> colors;
  int corner_radius = -1;   // -1 = follow density, else one of kCornerRadiusChoices
  std::string font_family;  // empty = system font
  BackgroundOptions background;
};

inline constexpr int kCornerRadiusChoices[] = {-1, 0, 4, 8, 12, 16};

// A colour a person may override. Status, banner, disabled, provenance, pill and chip tones
// are deliberately not here: a warning or a block must keep reading as one.
struct ColorToken {
  const char* id;
  const char* label;
  const char* group;
};
const std::vector<ColorToken>& color_tokens();  // 20 tokens
bool is_color_token(std::string_view id);

std::string background_fit_id(BackgroundFit fit);
BackgroundFit parse_background_fit(std::string_view id);
bool is_background_fit_id(std::string_view id);
// The layer in force for options.theme_id.
BackgroundLayer effective_background(const ThemeOptions& options);
// Enabled with a path set (whether the file loads is the window's business).
bool background_requested(const ThemeOptions& options);

// Validators shared by the preference catalog and the dialog (they guard text that reaches QSS
// or the file system).
bool is_valid_font_family(std::string_view family);    // [A-Za-z0-9 _.,'-]{0,128}
bool is_valid_background_path(std::string_view path);  // empty, or absolute, no scheme
bool is_corner_radius_choice(int radius);

// Every colour the stylesheet uses, after the accent, the per-theme overrides and the
// derived hover, pressed and soft shades: template name ("bg", "surface", "button_bg", ...)
// -> "#rrggbb". Painted views can read this to follow overrides.
std::map<std::string, std::string> resolved_palette(const ThemeOptions& options);

struct ContrastCheck {
  std::string foreground;  // token ids
  std::string background;
  double ratio = 0;
  bool blocking = false;  // below the 3:1 floor for a pair that must stay readable
};
inline constexpr double kContrastWarn = 4.5;
inline constexpr double kContrastFloor = 3.0;
// The text/background pairs a person can break with overrides, with their ratios.
std::vector<ContrastCheck> contrast_checks(const ThemeOptions& options);

// Opacity (0..255) of a status colour washed behind a table row: light enough that text in any
// status colour stays above kContrastFloor on it.
inline constexpr int kRowTintAlpha = 32;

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
// accent overrides, UI density, and font scaling clamped to [0.85, 2.00].
// Existing widget object names (statCard, pipelineRow, mutedLabel, taskTray*,
// headerBar, headerNavBtn, offlineBanner, persistentStatusBar, statusPill,
// toastOverlay, screen_status_strip, serverHostWarning) are preserved.
std::string stylesheet_for_theme(std::string_view theme_id);
std::string stylesheet_for_theme(std::string_view theme_id, double font_scale);
std::string stylesheet_for_theme(const ThemeOptions& options);

}  // namespace rp::dashboard
