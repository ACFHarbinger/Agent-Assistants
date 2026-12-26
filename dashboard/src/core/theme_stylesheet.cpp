#include "core/theme.hpp"
#include "core/theme_detail.hpp"

namespace rp::dashboard {
using namespace detail_theme;

namespace {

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
  const std::string tmpl = std::string(qss_controls()) + qss_shell();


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

  return substitute(tmpl + extra, tokens);
}

}  // namespace rp::dashboard
