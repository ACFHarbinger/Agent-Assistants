#include "core/agent_colors.hpp"
#include "core/theme.hpp"
#include "core/theme_detail.hpp"

namespace rp::dashboard {
using namespace detail_theme;

namespace {

// Buttons have their own shades, a step away from the input colour, so they read as controls
// on the window. The border is at least 3:1 against it.
struct ControlShades {
  const char* button_bg;
  const char* button_border;
  const char* button_hover;
  const char* button_pressed;
  const char* disabled_text;
};

ControlShades control_shades_for(std::string_view theme_id) {
  if (theme_id == "velvet") return {"#3b3447", "#7d7090", "#4a4159", "#2c2735", "#7d716c"};
  if (theme_id == "parchment") return {"#ddd3c0", "#8c7f6d", "#cdc0a8", "#c0b196", "#7f7265"};
  return {"#2a3a5c", "#5b6f99", "#364a75", "#1f2c47", "#64748b"};
}

// The accent mixed into `base`: strong enough to see on an input field, backed off until the
// text on it still reads.
std::string selection_fill(const std::string& accent, const std::string& base,
                           const std::string& text, bool is_light) {
  Rgb accent_rgb{};
  Rgb base_rgb{};
  if (!parse_hex_rgb(accent, accent_rgb) || !parse_hex_rgb(base, base_rgb)) return accent;
  std::string out;
  for (double mix = is_light ? 0.35 : 0.62; mix > 0.05; mix -= 0.05) {
    out = format_hex_rgb(blend_rgb(base_rgb, accent_rgb, mix));
    if (contrast_ratio(out, text) >= kContrastWarn) break;
  }
  return out;
}

std::string override_for(const ThemeOptions& opts, const char* token) {
  const auto set = opts.colors.find(opts.theme_id);
  if (set == opts.colors.end()) return {};
  const auto it = set->second.find(token);
  return it == set->second.end() ? std::string() : it->second;
}

std::string rgba_text(const std::string& hex, int percent) {
  Rgb c{};
  if (!parse_hex_rgb(hex, c)) return hex;
  return "rgba(" + std::to_string(c.r) + ", " + std::to_string(c.g) + ", " + std::to_string(c.b) +
         ", " + std::to_string(std::clamp(percent, 0, 100) * 255 / 100) + ")";
}

// One pass over the template: every @identifier found in `tokens` is replaced, anything else is
// copied, so no token can eat the start of a longer one.
std::string substitute(std::string_view tmpl, const std::map<std::string, std::string>& tokens) {
  std::string out;
  out.reserve(tmpl.size() + tmpl.size() / 4);
  for (size_t i = 0; i < tmpl.size();) {
    if (tmpl[i] != '@') {
      out.push_back(tmpl[i++]);
      continue;
    }
    size_t end = i + 1;
    while (end < tmpl.size() &&
           ((tmpl[end] >= 'a' && tmpl[end] <= 'z') || (tmpl[end] >= '0' && tmpl[end] <= '9') ||
            tmpl[end] == '_')) {
      ++end;
    }
    const auto it = tokens.find(std::string(tmpl.substr(i + 1, end - i - 1)));
    if (it == tokens.end()) {
      out.append(tmpl.substr(i, end - i));
    } else {
      out.append(it->second);
    }
    i = end;
  }
  return out;
}

}  // namespace

std::map<std::string, std::string> resolved_palette(const ThemeOptions& raw_options) {
  const ThemeOptions opts = normalize_theme_options(raw_options);
  const ThemePalette& p = palette_for(opts.theme_id);
  const bool is_light = (opts.theme_id == "parchment");
  std::map<std::string, std::string> t = {
      {"bg", p.bg},
      {"surface", p.bg_raised},
      {"surface_alt", p.bg_input},
      {"surface_hover", p.surface_hover},
      {"border", p.border},
      {"border_strong", p.border_strong},
      {"text", p.text},
      {"text_secondary", p.text_secondary},
      {"muted", p.text_muted},
      {"bg_sidebar", p.bg_sidebar},
      {"raised", p.bg_raised},
      {"input", p.bg_input},
      {"section", p.header_section},
      {"header_border", p.header_border},
      {"disabled_bg", p.disabled_bg},
      {"disabled_text", p.disabled_text},
      {"banner_bg", p.banner_bg},
      {"banner_border", p.banner_border},
      {"banner_text", p.banner_text},
      {"ok", p.ok},
      {"ok_bg", p.ok_bg},
      {"warn", p.warn},
      {"warn_bg", p.warn_bg},
      {"error", p.error},
      {"error_bg", p.error_bg},
      {"info", p.info},
      {"info_bg", p.info_bg},
      {"est", p.est},
      {"est_bg", p.est_bg},
      {"danger_text", p.danger_text},
      {"danger_hover_text", "#ffffff"},
  };
  // Surfaces, text and borders the person chose, before anything derives from them.
  static const std::pair<const char*, const char*> kDirect[] = {
      {"window_bg", "bg"},           {"sidebar_bg", "bg_sidebar"},
      {"surface", "surface"},        {"surface_alt", "surface_alt"},
      {"surface_hover", "surface_hover"}, {"text", "text"},
      {"text_secondary", "text_secondary"}, {"text_muted", "muted"},
      {"border", "border"},          {"border_strong", "border_strong"},
  };
  for (const auto& [token, name] : kDirect) {
    if (auto hex = override_for(opts, token); !hex.empty()) t[name] = hex;
  }

  // Accent: the theme's own override beats the shared accent, which beats the palette.
  std::string accent = p.accent;
  std::string accent_hover = p.accent_hover;
  std::string accent_soft = p.accent_soft;
  std::string accent_text = p.accent_text;
  std::string chosen = override_for(opts, "accent");
  if (chosen.empty()) chosen = opts.accent_override;
  if (!chosen.empty()) {
    accent = chosen;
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
        parse_hex_rgb(t["bg"], bg_rgb);
        accent_hover = is_light ? format_hex_rgb(blend_rgb(accent_rgb, {0, 0, 0}, 0.16))
                                : format_hex_rgb(blend_rgb(accent_rgb, {255, 255, 255}, 0.20));
        accent_soft = is_light ? format_hex_rgb(blend_rgb({255, 255, 255}, accent_rgb, 0.15))
                               : format_hex_rgb(blend_rgb(bg_rgb, accent_rgb, 0.22));
      }
      // Choose high-contrast foreground for bright custom/preset accents.
      accent_text = (relative_luminance(accent_rgb) > 0.36) ? "#090e1a" : "#ffffff";
    }
  }
  if (auto hex = override_for(opts, "accent_hover"); !hex.empty()) accent_hover = hex;
  if (auto hex = override_for(opts, "accent_text"); !hex.empty()) accent_text = hex;
  t["accent"] = accent;
  t["accent_hover"] = accent_hover;
  t["accent_soft"] = accent_soft;
  t["accent_text"] = accent_text;

  // Buttons, selection and focus follow the tokens above unless chosen themselves; a chosen
  // button colour also re-derives its hover and pressed shades.
  const ControlShades shades = control_shades_for(opts.theme_id);
  const std::string button_bg = override_for(opts, "button_bg");
  const bool own_inputs = !override_for(opts, "surface_alt").empty();
  const bool own_hover = own_inputs || !override_for(opts, "surface_hover").empty();
  t["button_bg"] = !button_bg.empty() ? button_bg : own_inputs ? t["surface_alt"] : shades.button_bg;
  t["button_border"] =
      override_for(opts, "border_strong").empty() ? shades.button_border : t["border_strong"];
  t["button_text"] = t["text"];
  t["button_hover"] = own_hover ? t["surface_hover"] : shades.button_hover;
  t["button_pressed"] = own_inputs ? t["bg"] : shades.button_pressed;
  t["disabled_text"] = shades.disabled_text;
  Rgb button_rgb{};
  if (!button_bg.empty() && parse_hex_rgb(button_bg, button_rgb)) {
    t["button_hover"] = is_light ? format_hex_rgb(blend_rgb(button_rgb, {0, 0, 0}, 0.06))
                                 : format_hex_rgb(blend_rgb(button_rgb, {255, 255, 255}, 0.10));
    t["button_pressed"] = format_hex_rgb(blend_rgb(button_rgb, {0, 0, 0}, is_light ? 0.14 : 0.25));
  }
  t["selection_bg"] =
      selection_fill(accent, is_light ? std::string("#ffffff") : t["bg"], t["text"], is_light);
  t["selection_text"] = t["text"];
  t["focus_ring"] = t["accent"];
  for (const char* token : {"button_text", "button_hover", "button_pressed", "selection_bg",
                            "selection_text", "focus_ring"}) {
    if (auto hex = override_for(opts, token); !hex.empty()) t[token] = hex;
  }
  return t;
}

std::string stylesheet_for_theme(const ThemeOptions& raw_options) {
  const ThemeOptions opts = normalize_theme_options(raw_options);
  const DensityMetrics dm = metrics_for_density(opts.density);
  const double scale = opts.font_scale;

  auto px = [scale](int base) {
    return std::to_string(std::max(8, static_cast<int>(std::llround(base * scale)))) + "px";
  };
  auto raw_px = [](int v) { return std::to_string(v) + "px"; };

  std::map<std::string, std::string> tokens = resolved_palette(opts);
  tokens["canvas"] = tokens["bg"];
  // Provenance badges and status pills keep the stock palette: they are not overridable.
  const ThemePalette& stock = palette_for(opts.theme_id);
  tokens["stock_surface_alt"] = stock.bg_input;
  tokens["stock_border_strong"] = stock.border_strong;
  tokens["stock_muted"] = stock.text_muted;
  tokens["btn_pad"] = raw_px(dm.btn_pad_v) + " " + raw_px(dm.btn_pad_h);
  tokens["input_pad"] = raw_px(std::max(3, dm.btn_pad_v - 1)) + " " +
                        raw_px(std::max(6, dm.btn_pad_h - 3));
  tokens["card_pad"] = raw_px(dm.card_pad);
  tokens["row_height"] = raw_px(dm.row_height);
  if (opts.corner_radius >= 0) {
    tokens["radius_sm"] = raw_px(std::max(0, opts.corner_radius - 2));
    tokens["radius_md"] = raw_px(opts.corner_radius);
  } else {
    tokens["radius_sm"] = raw_px(std::max(4, dm.radius - 2));
    tokens["radius_md"] = raw_px(dm.radius);
  }
  tokens["fs_stat_val"] = px(22);
  tokens["fs_caption"] = px(11);
  tokens["fs_sub"] = px(10);
  tokens["fs_base"] = px(13);

  // Placeholders are @token so they never collide with QSS braces.
  const char* tmpl = R"(
      QMainWindow, QWidget {
        background: @canvas; color: @text; font-size: @fs_base;
        selection-background-color: @selection_bg; selection-color: @selection_text;
      }
      QStackedWidget, QScrollArea, QAbstractScrollArea { background: @canvas; border: none; }
      QTreeWidget, QLineEdit, QComboBox, QPlainTextEdit, QListWidget, QTableWidget, QSpinBox,
      QTextEdit {
        background: @surface_alt; border: 1px solid @border_strong; padding: @input_pad;
        border-radius: @radius_sm; color: @text;
        selection-background-color: @selection_bg; selection-color: @selection_text;
      }
      QTreeWidget:focus, QLineEdit:focus, QComboBox:focus, QPlainTextEdit:focus,
      QListWidget:focus, QTableWidget:focus, QSpinBox:focus, QTextEdit:focus {
        border: 2px solid @focus_ring;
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
        background: @button_bg; color: @button_text; border: 1px solid @button_border;
        padding: @btn_pad; border-radius: @radius_sm; font-weight: 600;
      }
      QPushButton:hover {
        background: @button_hover; border: 1px solid @accent; color: @button_text;
      }
      QPushButton:pressed { background: @button_pressed; }
      QPushButton:disabled {
        background: @disabled_bg; color: @disabled_text; border: 1px solid @border;
      }
      QPushButton:focus { border: 2px solid @focus_ring; }

      QToolButton#extractStripHold {
        background: @button_bg; color: @button_text; border: 1px solid @button_border;
        padding: @btn_pad; padding-right: 26px; border-radius: @radius_sm; font-weight: 600;
      }
      QToolButton#extractStripHold:hover { background: @button_hover; border: 1px solid @accent; }
      QToolButton#extractStripHold:disabled {
        background: @disabled_bg; color: @disabled_text; border: 1px solid @border;
      }
      QToolButton#extractStripHold::menu-button {
        width: 20px; border-left: 1px solid @button_border;
      }

      QPushButton[role="secondary"] {
        background: @button_bg; color: @button_text; border: 1px solid @button_border;
      }
      QPushButton[role="secondary"]:hover {
        background: @button_hover; border: 1px solid @accent; color: @button_text;
      }
      QPushButton[role="secondary"]:focus { border: 2px solid @focus_ring; }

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
        border: 2px solid @focus_ring; color: @text;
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
        border: 2px solid @focus_ring;
      }
      QPushButton[role="danger"]:disabled {
        background: @disabled_bg; color: @disabled_text; border: 1px solid @border;
      }

      QPushButton#inspectorDrawerClose {
        padding: 0px; font-weight: 700;
      }
      QPushButton#inspectorDrawerClose:focus {
        border: 2px solid @focus_ring;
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
        border: 2px solid @focus_ring;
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
        border: 2px solid @focus_ring; color: @text;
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
        border: 2px solid @focus_ring;
      }
      QPushButton#accentSwatch[selected="true"] {
        background: @accent_soft; border: 2px solid @accent; color: @text;
      }

      /* Text tones for labels, small print, framed notices and image placeholders */
      QLabel[tone="muted"] { color: @muted; }
      QLabel[tone="secondary"] { color: @text_secondary; }
      QLabel[tone="ok"] { color: @ok; }
      QLabel[tone="warn"] { color: @warn; }
      QLabel[tone="error"] { color: @error; }
      QLabel[tone="info"] { color: @info; }
      QLabel[caption="true"] { font-size: @fs_caption; }
      QLabel[boxed="true"] { border: 1px solid @border; border-radius: @radius_sm; padding: 6px; }
      QLabel[boxed="true"][tone="warn"] { border: 1px solid @warn; }
      QLabel[boxed="true"][tone="error"] { border: 1px solid @error; }
      QLabel[tagChip="true"] { border: 1px solid @border_strong; border-radius: 3px; padding: 1px 4px; }
      QToolButton#reviewCell { border: 2px solid @border_strong; border-radius: 4px; padding: 2px; }
      QToolButton#reviewCell[unreviewed="true"] { border: 2px solid @info; }
      QToolButton#reviewCell:checked, QToolButton#reviewCell:focus { border: 2px solid @focus_ring; }
      QLabel[imageWell="empty"] { background: @surface_alt; color: @muted; }
      QLabel[imageWell="missing"] { background: @warn_bg; color: @warn; border: 1px dashed @warn; }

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
        background: @stock_surface_alt; color: @stock_muted; border: 1px solid @stock_border_strong;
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
        border: 2px solid @focus_ring; color: @text;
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
      QPushButton#statCard:focus { border: 2px solid @focus_ring; color: @text; }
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
        border: 2px solid @focus_ring; color: @text;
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
      QPushButton#statusPill:focus { border: 2px solid @focus_ring; }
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
        background: @stock_surface_alt; border: 1px solid @stock_border_strong; color: @stock_muted;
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
      QTabBar { background: @canvas; }
      QTabBar::tab {
        background: transparent; color: @muted; border: 1px solid transparent;
        border-bottom: 2px solid transparent; border-radius: @radius_sm;
        padding: @btn_pad; margin-right: 2px; font-weight: 600;
      }
      QTabBar::tab:hover { background: @surface_alt; color: @text; }
      QTabBar::tab:selected {
        background: @surface_hover; color: @text; border-bottom: 2px solid @accent;
      }
      QTabBar::tab:focus { border: 2px solid @focus_ring; }
      QTabWidget::pane { border: 1px solid @border; background: @canvas; border-radius: @radius_sm; }
      QStatusBar, QStatusBar QLabel { background: @canvas; color: @muted; }
      QSplitter::handle { background: @border; width: 3px; height: 3px; }
      QSplitter::handle:hover { background: @accent; }
      QTreeWidget::item, QListWidget::item, QTableWidget::item {
        min-height: @row_height;
      }
      QTreeWidget::item:selected, QListWidget::item:selected, QTableWidget::item:selected {
        background: @selection_bg; color: @selection_text;
      }
      QTreeWidget::item:hover, QListWidget::item:hover { background: @surface_hover; }
      QMenu { background: @surface; color: @text; border: 1px solid @border_strong; }
      QMenu::item:selected { background: @selection_bg; color: @selection_text; }
      QToolTip { background: @surface; color: @text; border: 1px solid @border_strong; }
      QScrollBar:vertical { background: @canvas; width: 10px; margin: 0; }
      QScrollBar::handle:vertical { background: @border_strong; min-height: 24px; border-radius: 4px; }
      QScrollBar:horizontal { background: @canvas; height: 10px; margin: 0; }
      QScrollBar::handle:horizontal { background: @border_strong; min-width: 24px; border-radius: 4px; }
      QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
      QCheckBox { background: transparent; spacing: 6px; }
      QCheckBox::indicator {
        width: 14px; height: 14px; border: 1px solid @muted;
        border-radius: 3px; background: @surface_alt;
      }
      QCheckBox::indicator:hover, QCheckBox::indicator:focus { border: 2px solid @accent; }
      QCheckBox::indicator:checked { background: @accent; border: 1px solid @accent; }
      QCheckBox::indicator:disabled { background: @disabled_bg; border: 1px solid @disabled_text; }
      QCheckBox::indicator:checked:disabled { background: @disabled_text; }
      QComboBox QAbstractItemView {
        background: @surface_alt; color: @text; border: 1px solid @border_strong;
        selection-background-color: @selection_bg; selection-color: @selection_text;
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


  // Rules that exist only for a choice the person made, so the stock theme is unchanged.
  std::string extra;
  if (!override_for(opts, "sidebar_bg").empty()) {
    extra += R"(
      QWidget#navSidebar, QWidget#navSidebar QLabel { background: @bg_sidebar; }
    )";
  }
  if (!override_for(opts, "button_bg").empty() || !override_for(opts, "button_pressed").empty()) {
    extra += R"(
      QPushButton[role="secondary"]:pressed, QPushButton[role="ghost"]:pressed {
        background: @button_pressed;
      }
    )";
  }
  // A background image: containers turn transparent so the canvas under them shows; cards,
  // inputs and the sidebar may be see-through; dialogs, menus, popups and tooltips stay solid.
  if (background_requested(opts)) {
    tokens["surface_solid"] = tokens["surface"];
    tokens["surface_alt_solid"] = tokens["surface_alt"];
    tokens["bg_solid"] = tokens["bg"];
    tokens["canvas"] = "transparent";
    // The sidebar keeps its own fill (the window colour unless chosen) so the navigation never
    // sits straight on the image.
    tokens["sidebar_fill"] =
        override_for(opts, "sidebar_bg").empty() ? tokens["bg"] : tokens["bg_sidebar"];
    const int alpha = opts.background.surface_opacity;
    if (alpha < 100) {
      for (const char* name : {"surface", "surface_alt", "bg_sidebar", "sidebar_fill"}) {
        tokens[name] = rgba_text(tokens[name], alpha);
      }
    }
    extra += R"(
      QWidget#navSidebar { background: @sidebar_fill; }
      QDialog { background: @bg_solid; }
      QMenu, QToolTip { background: @surface_solid; }
      QComboBox QAbstractItemView { background: @surface_alt_solid; }
    )";
  }

  return substitute(std::string(tmpl) + extra, tokens);
}

}  // namespace rp::dashboard
