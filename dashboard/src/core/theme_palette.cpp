// The colours of a theme after a person's choices: resolved_palette() and what it derives.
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

}  // namespace

namespace detail_theme {

std::string override_for(const ThemeOptions& opts, const char* token) {
  const auto set = opts.colors.find(opts.theme_id);
  if (set == opts.colors.end()) return {};
  const auto it = set->second.find(token);
  return it == set->second.end() ? std::string() : it->second;
}

}  // namespace detail_theme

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

}  // namespace rp::dashboard
