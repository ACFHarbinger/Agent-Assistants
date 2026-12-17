#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "core/agent_colors.hpp"
#include "core/theme.hpp"

using namespace rp::dashboard;

namespace {

int g_checks = 0;
int g_failures = 0;

void check(bool cond, const std::string& label) {
  ++g_checks;
  if (!cond) {
    std::cerr << "FAIL: " << label << "\n";
    ++g_failures;
  }
}

void test_default_and_palettes() {
  check(std::string(kDefaultThemeId) == "velvet", "velvet is the default theme, as in the catalog");
  check(normalize_theme_id("obsidian") == "obsidian", "obsidian id");
  check(normalize_theme_id("velvet") == "velvet", "velvet id");
  check(normalize_theme_id("parchment") == "parchment", "parchment id");
  check(normalize_theme_id("  VELVET ") == "velvet", "case-insensitive trimmed id");
  check(normalize_theme_id("unknown") == "velvet", "unknown falls back to the default");
  check(normalize_theme_id("") == "velvet", "empty falls back to the default");

  const auto ids = known_theme_ids();
  check(ids.size() == 3 && ids[0] == "obsidian" && ids[1] == "velvet" && ids[2] == "parchment",
        "three themes with obsidian first");

  const auto& obs = palette_for("obsidian");
  check(std::string(obs.bg) == "#090e1a", "obsidian bg");
  check(std::string(obs.bg_sidebar) == "#0b1120", "obsidian bg_sidebar");
  check(std::string(obs.bg_raised) == "#0f172a", "obsidian surface");
  check(std::string(obs.bg_input) == "#162033", "obsidian surface_alt");
  check(std::string(obs.surface_hover) == "#1e293b", "obsidian surface_hover");
  check(std::string(obs.border) == "#1e293b", "obsidian border");
  check(std::string(obs.border_strong) == "#334155", "obsidian border_strong");
  check(std::string(obs.text) == "#f8fafc", "obsidian text");
  check(std::string(obs.text_secondary) == "#cbd5e1", "obsidian text_secondary");
  check(std::string(obs.text_muted) == "#94a3b8", "obsidian muted");
  check(std::string(obs.accent) == "#6366f1", "obsidian accent");
  check(std::string(obs.accent_hover) == "#818cf8", "obsidian accent_hover");
  check(std::string(obs.accent_soft) == "#1e1b4b", "obsidian accent_soft");
  check(std::string(obs.ok) == "#10b981" && std::string(obs.ok_bg) == "#064e3b", "obsidian ok");
  check(std::string(obs.warn) == "#eab308" && std::string(obs.warn_bg) == "#422006",
        "obsidian warn");
  check(std::string(obs.error) == "#ef4444" && std::string(obs.error_bg) == "#450a0a",
        "obsidian error");
  check(std::string(obs.info) == "#38bdf8" && std::string(obs.info_bg) == "#082f49",
        "obsidian info");
  check(std::string(obs.est) == "#a855f7" && std::string(obs.est_bg) == "#3b0764", "obsidian est");

  const auto& vel = palette_for("velvet");
  check(std::string(vel.bg) == "#131116" && std::string(vel.accent) == "#d95d50",
        "velvet rebuilt tokens");
  check(std::string(vel.bg_raised) == "#1c1922" && std::string(vel.accent_soft) == "#3a1e1d",
        "velvet surface & soft accent");

  const auto& par = palette_for("parchment");
  check(std::string(par.bg) == "#f6f2ea" && std::string(par.accent) == "#4f46e5",
        "parchment rebuilt tokens");
  check(std::string(par.bg_raised) == "#ffffff" && std::string(par.text) == "#1e1916",
        "parchment light surface & text");
}

void test_density_and_accents() {
  check(density_id(UiDensity::Compact) == "compact", "compact id");
  check(density_id(UiDensity::Comfortable) == "comfortable", "comfortable id");
  check(density_id(UiDensity::Spacious) == "spacious", "spacious id");
  check(density_label(UiDensity::Compact) == "Compact", "compact label");
  check(density_label(UiDensity::Comfortable) == "Comfortable", "comfortable label");
  check(density_label(UiDensity::Spacious) == "Spacious", "spacious label");
  check(parse_density("compact") == UiDensity::Compact, "parse compact");
  check(parse_density("SPACIOUS") == UiDensity::Spacious, "parse spacious");
  check(parse_density("bogus") == UiDensity::Comfortable, "parse fallback comfortable");

  const auto m_c = metrics_for_density(UiDensity::Compact);
  const auto m_m = metrics_for_density(UiDensity::Comfortable);
  const auto m_s = metrics_for_density(UiDensity::Spacious);
  check(m_c.row_height == 26 && m_c.btn_pad_v == 4 && m_c.btn_pad_h == 9 && m_c.card_pad == 10,
        "compact metrics");
  check(m_m.row_height == 34 && m_m.btn_pad_v == 6 && m_m.btn_pad_h == 13 && m_m.card_pad == 14,
        "comfortable metrics");
  check(m_s.row_height == 42 && m_s.btn_pad_v == 9 && m_s.btn_pad_h == 16 && m_s.card_pad == 18,
        "spacious metrics");

  const auto& presets = accent_presets();
  check(presets.size() == 6, "six accent presets");
  check(std::string(presets[0].hex) == "#6366f1", "preset 0 indigo");
  check(std::string(presets[1].hex) == "#38bdf8", "preset 1 cyan");
  check(std::string(presets[2].hex) == "#a855f7", "preset 2 violet");
  check(std::string(presets[3].hex) == "#10b981", "preset 3 emerald");
  check(std::string(presets[4].hex) == "#f59e0b", "preset 4 amber");
  check(std::string(presets[5].hex) == "#e11d48", "preset 5 rose");

  check(is_valid_hex_color("#6366f1"), "valid hex");
  check(!is_valid_hex_color("6366f1"), "is_valid requires leading #");
  check(!is_valid_hex_color("#12345g"), "invalid hex char rejected");
  check(normalize_hex_color("  #AABBCC ") == "#aabbcc", "normalize uppercase hex");
  check(normalize_hex_color("10B981") == "#10b981", "normalize 6-digit bare hex");
  check(normalize_hex_color("not-a-hex").empty(), "normalize rejects invalid hex");
}

void test_stylesheet_semantics_and_compat() {
  for (std::string_view tid : known_theme_ids()) {
    const std::string qss = stylesheet_for_theme(tid);
    check(qss.find('@') == std::string::npos,
          std::string(tid) + ": zero unsubstituted @ placeholders");
    check(qss.find(palette_for(tid).bg) != std::string::npos, std::string(tid) + ": contains bg");
    check(qss.find("QPushButton[role=\"primary\"]") != std::string::npos,
          std::string(tid) + ": primary role");
    check(qss.find("QPushButton[role=\"ghost\"]") != std::string::npos,
          std::string(tid) + ": ghost role");
    check(qss.find("QPushButton[role=\"danger\"]") != std::string::npos,
          std::string(tid) + ": danger role");
    check(qss.find("QFrame[card=\"true\"]") != std::string::npos,
          std::string(tid) + ": semantic card");
    check(qss.find("QLabel[provenance=\"measured\"]") != std::string::npos &&
              qss.find("QLabel[provenance=\"estimated\"]") != std::string::npos &&
              qss.find("QLabel[provenance=\"unknown\"]") != std::string::npos,
          std::string(tid) + ": provenance badges");
    check(qss.find("pillTone=\"ok\"") != std::string::npos &&
              qss.find("pillTone=\"warn\"") != std::string::npos &&
              qss.find("pillTone=\"error\"") != std::string::npos &&
              qss.find("pillTone=\"info\"") != std::string::npos &&
              qss.find("pillTone=\"muted\"") != std::string::npos,
          std::string(tid) + ": status pill tones");
    check(qss.find("QPushButton#statCard") != std::string::npos &&
              qss.find("QFrame#persistentStatusBar") != std::string::npos &&
              qss.find("QFrame#toastOverlay") != std::string::npos &&
              qss.find("QFrame#screen_status_strip") != std::string::npos,
          std::string(tid) + ": legacy object names preserved");
    check(qss.find("QPushButton[role=\"primary\"]:focus") != std::string::npos &&
              qss.find("QPushButton[role=\"secondary\"]:focus") != std::string::npos &&
              qss.find("QPushButton[role=\"ghost\"]:focus") != std::string::npos &&
              qss.find("QPushButton[role=\"danger\"]:focus") != std::string::npos &&
              qss.find("QPushButton#inspectorDrawerClose") != std::string::npos,
          std::string(tid) + ": role focus rings and inspector close button styled");
  }

  // Verify default QPushButton is neutral Secondary (@button_bg), not filled accent.
  const std::string obs_qss = stylesheet_for_theme("obsidian");
  const size_t btn_pos = obs_qss.find("QPushButton {");
  check(btn_pos != std::string::npos, "default QPushButton rule exists");
  if (btn_pos != std::string::npos) {
    const std::string btn_block = obs_qss.substr(btn_pos, 180);
    check(btn_block.find("#2a3a5c") != std::string::npos,
          "default QPushButton uses the neutral button fill");
    check(btn_block.find("#6366f1") == std::string::npos,
          "default QPushButton does not use filled @accent");
  }

  // Verify accent override (preset + custom) and density reflection.
  ThemeOptions custom;
  custom.theme_id = "obsidian";
  custom.accent_override = "#10b981";
  custom.density = UiDensity::Spacious;
  custom.font_scale = 1.25;
  const std::string custom_qss = stylesheet_for_theme(custom);
  check(custom_qss.find('@') == std::string::npos, "custom options QSS has no @ placeholders");
  check(custom_qss.find("#10b981") != std::string::npos, "preset accent override applied");
  check(custom_qss.find("9px 16px") != std::string::npos, "spacious button padding applied");
  check(custom_qss.find("42px") != std::string::npos, "spacious row height applied");

  ThemeOptions arbitrary_hex;
  arbitrary_hex.theme_id = "parchment";
  arbitrary_hex.accent_override = "FF8800";
  arbitrary_hex.density = UiDensity::Compact;
  arbitrary_hex.font_scale = 0.50;  // clamps to 0.85
  const ThemeOptions norm = normalize_theme_options(arbitrary_hex);
  check(norm.accent_override == "#ff8800", "normalized custom hex");
  check(std::fabs(norm.font_scale - kThemeMinFontScale) < 1e-6, "clamped min font scale");
  const std::string arb_qss = stylesheet_for_theme(arbitrary_hex);
  check(arb_qss.find('@') == std::string::npos && arb_qss.find("#ff8800") != std::string::npos &&
            arb_qss.find("4px 9px") != std::string::npos,
        "arbitrary custom hex & compact density applied");

  // Non-finite font scale falls back safely to 1.0.
  ThemeOptions nan_opts;
  nan_opts.font_scale = std::numeric_limits<double>::quiet_NaN();
  check(std::fabs(normalize_theme_options(nan_opts).font_scale - 1.0) < 1e-6,
        "NaN font_scale falls back to 1.0");
  const std::string compat_qss = stylesheet_for_theme("velvet", 1.2);
  check(compat_qss.find('@') == std::string::npos && compat_qss.find("#131116") != std::string::npos,
        "2-arg stylesheet_for_theme overload compatible");
}


uint64_t fnv1a(const std::string& text) {
  uint64_t hash = 1469598103934665603ULL;
  for (const unsigned char c : text) {
    hash ^= c;
    hash *= 1099511628211ULL;
  }
  return hash;
}

std::string block(const std::string& qss, const std::string& from, const std::string& to) {
  const auto begin = qss.find(from);
  const auto end = qss.find(to, begin == std::string::npos ? 0 : begin);
  if (begin == std::string::npos || end == std::string::npos) return {};
  return qss.substr(begin, end - begin);
}

// FNV-1a of stylesheet_for_theme() for the stock themes (last regenerated for the visible
// tab and checkbox focus rings). With every option at its default the output must stay byte-identical.
void test_stock_output_unchanged() {
  struct Golden {
    const char* theme;
    int density;
    const char* accent;
    double scale;
    uint64_t hash;
  };
  static const Golden kGolden[] = {
      {"obsidian", 0, "", 1.0, 0x33af854cfe8ed7e0ULL},
      {"obsidian", 0, "", 1.2, 0xa73df01a63286a74ULL},
      {"obsidian", 0, "#10b981", 1.0, 0xa51d19ecb8f60e04ULL},
      {"obsidian", 0, "#10b981", 1.2, 0xf535fffec2ba93d0ULL},
      {"obsidian", 0, "#123456", 1.0, 0x31194bf9fbffa91bULL},
      {"obsidian", 0, "#123456", 1.2, 0x868b21b09185174bULL},
      {"obsidian", 1, "", 1.0, 0x54ab128d7065b979ULL},
      {"obsidian", 1, "", 1.2, 0x85e3fce05bf3c14fULL},
      {"obsidian", 1, "#10b981", 1.0, 0xcc922e11fc4577f5ULL},
      {"obsidian", 1, "#10b981", 1.2, 0x16d97bfe65a9919bULL},
      {"obsidian", 1, "#123456", 1.0, 0x8e433d1d19f207e2ULL},
      {"obsidian", 1, "#123456", 1.2, 0xddc6dcb9dc436228ULL},
      {"obsidian", 2, "", 1.0, 0xc577dbdb7085cb53ULL},
      {"obsidian", 2, "", 1.2, 0x60b444ba237adf85ULL},
      {"obsidian", 2, "#10b981", 1.0, 0x13d0713d3ca0f849ULL},
      {"obsidian", 2, "#10b981", 1.2, 0xff897f3e5fd2bd43ULL},
      {"obsidian", 2, "#123456", 1.0, 0x5e7533b269e12d16ULL},
      {"obsidian", 2, "#123456", 1.2, 0x03fa14c1cd661bfcULL},
      {"velvet", 0, "", 1.0, 0x228891bc2c91a8e4ULL},
      {"velvet", 0, "", 1.2, 0xb913e915dbba336cULL},
      {"velvet", 0, "#10b981", 1.0, 0xdcd32d6a24b2c73eULL},
      {"velvet", 0, "#10b981", 1.2, 0x46bedfd870469942ULL},
      {"velvet", 0, "#123456", 1.0, 0x0c7b2457a66e7c64ULL},
      {"velvet", 0, "#123456", 1.2, 0xa0843300f5ad12fcULL},
      {"velvet", 1, "", 1.0, 0xb7ca33f599211fdfULL},
      {"velvet", 1, "", 1.2, 0x4d71a2fda7a40c89ULL},
      {"velvet", 1, "#10b981", 1.0, 0xb0c5f76adf6ccec9ULL},
      {"velvet", 1, "#10b981", 1.2, 0x6d2f6e9e8ec35dcfULL},
      {"velvet", 1, "#123456", 1.0, 0x33a1de820aadbeb5ULL},
      {"velvet", 1, "#123456", 1.2, 0xc0ece9ab376219e3ULL},
      {"velvet", 2, "", 1.0, 0xf83c9c900296dd79ULL},
      {"velvet", 2, "", 1.2, 0xf5b4f494db86ed3fULL},
      {"velvet", 2, "#10b981", 1.0, 0x0d555b87b6bbd0bdULL},
      {"velvet", 2, "#10b981", 1.2, 0xd87dd1168fd64defULL},
      {"velvet", 2, "#123456", 1.0, 0xd2d13f0c5ebf53f9ULL},
      {"velvet", 2, "#123456", 1.2, 0xb3d614cfd754186fULL},
      {"parchment", 0, "", 1.0, 0x786894d0ad6f733bULL},
      {"parchment", 0, "", 1.2, 0x905296803bf054c7ULL},
      {"parchment", 0, "#10b981", 1.0, 0x37d2279ba41e5990ULL},
      {"parchment", 0, "#10b981", 1.2, 0xa2028e38425a4d64ULL},
      {"parchment", 0, "#123456", 1.0, 0x136190d1e9e55f8eULL},
      {"parchment", 0, "#123456", 1.2, 0xebe1fbec15225f12ULL},
      {"parchment", 1, "", 1.0, 0xaa716258df3fa476ULL},
      {"parchment", 1, "", 1.2, 0xe6dbd21ab26a5c50ULL},
      {"parchment", 1, "#10b981", 1.0, 0xe828748fd30774dfULL},
      {"parchment", 1, "#10b981", 1.2, 0xede73145920722a5ULL},
      {"parchment", 1, "#123456", 1.0, 0xe9ae2b09e90516ebULL},
      {"parchment", 1, "#123456", 1.2, 0x94f3a2bce9946eb5ULL},
      {"parchment", 2, "", 1.0, 0x264b9b17a445ca54ULL},
      {"parchment", 2, "", 1.2, 0x62987cb4767e6edeULL},
      {"parchment", 2, "#10b981", 1.0, 0xf79d6958f6e4af33ULL},
      {"parchment", 2, "#10b981", 1.2, 0x2293254cc04865e9ULL},
      {"parchment", 2, "#123456", 1.0, 0x8147f67cc780dea5ULL},
      {"parchment", 2, "#123456", 1.2, 0x41d06351df1c9d3fULL},
  };
  const auto stock = stylesheet_for_theme("obsidian", 1.0);
  check(stock.find("QTabBar::tab:focus { border: 2px solid") != std::string::npos &&
            stock.find("QCheckBox::indicator:focus { border: 2px solid") != std::string::npos,
        "tabs and checkboxes have a two-pixel focus ring");
  int matched = 0;
  for (const auto& g : kGolden) {
    ThemeOptions o;
    o.theme_id = g.theme;
    o.density = static_cast<UiDensity>(g.density);
    o.accent_override = g.accent;
    o.font_scale = g.scale;
    if (fnv1a(stylesheet_for_theme(o)) == g.hash) ++matched;
    // A background that is on but has no image, and empty overrides, change nothing.
    o.background.enabled = true;
    o.colors[g.theme]["text"] = "";
    if (fnv1a(stylesheet_for_theme(o)) == g.hash) ++matched;
  }
  check(matched == 2 * static_cast<int>(std::size(kGolden)),
        "stock stylesheet is byte-identical for every theme, density, accent and scale (" +
            std::to_string(matched) + ")");
}

void test_colour_overrides() {
  check(color_tokens().size() == 20, "20 overridable colour tokens");
  for (std::string_view theme : known_theme_ids()) {
    ThemeOptions stock;
    stock.theme_id = std::string(theme);
    const std::string stock_qss = stylesheet_for_theme(stock);
    for (const auto& token : color_tokens()) {
      ThemeOptions o = stock;
      o.colors[std::string(theme)][token.id] = "#123457";
      const std::string qss = stylesheet_for_theme(o);
      check(qss.find("#123457") != std::string::npos,
            std::string(theme) + " override reaches the stylesheet: " + token.id);
      // An override for another theme does nothing here.
      ThemeOptions other = stock;
      other.colors[theme == "velvet" ? "parchment" : "velvet"][token.id] = "#123457";
      check(stylesheet_for_theme(other) == stock_qss,
            std::string(theme) + " ignores another theme's " + token.id);
    }
  }
  ThemeOptions o;
  o.theme_id = "obsidian";
  auto& set = o.colors["obsidian"];
  set["button_bg"] = "#204060";
  set["button_text"] = "#fafafa";
  set["focus_ring"] = "#ff00aa";
  set["selection_bg"] = "#335577";
  set["window_bg"] = "#0a0a0a";
  const std::string qss = stylesheet_for_theme(o);
  check(qss.find("QPushButton {\n        background: #204060; color: #fafafa;") != std::string::npos,
        "button colour and text reach the default QPushButton rule");
  check(qss.find("QPushButton:focus { border: 2px solid #ff00aa; }") != std::string::npos,
        "focus ring reaches :focus borders");
  check(qss.find("QMenu::item:selected { background: #335577;") != std::string::npos,
        "selection reaches menus");
  check(qss.find("QMainWindow, QWidget {\n        background: #0a0a0a;") != std::string::npos,
        "window colour reaches the window rule");
  check(qss.find("QPushButton[role=\"secondary\"]:pressed") != std::string::npos,
        "a chosen button colour adds the pressed rules for secondary and ghost");
  const auto resolved = resolved_palette(o);
  check(resolved.at("button_hover") != palette_for("obsidian").surface_hover &&
            resolved.at("button_pressed") != std::string("#0a0a0a"),
        "hover and pressed re-derive from a chosen button colour");

  // Status, banner, disabled, provenance and pill tones never move, whatever is overridden.
  ThemeOptions all = o;
  for (const auto& token : color_tokens()) all.colors["obsidian"][token.id] = "#123457";
  ThemeOptions plain;
  plain.theme_id = "obsidian";
  const std::string a = stylesheet_for_theme(all);
  const std::string b = stylesheet_for_theme(plain);
  for (const auto& [from, to] : std::vector<std::pair<std::string, std::string>>{
           {"/* Provenance badges */", "/* Header bar"},
           {"QPushButton#statusPill[pillTone=\"ok\"]", "QLabel#serverHostWarning"},
           {"QPushButton[role=\"danger\"] {", "QPushButton[role=\"danger\"]:focus"},
           {"QFrame#offlineBanner {", "QLabel#mutedLabel"},
       }) {
    const std::string left = block(a, from, to);
    check(!left.empty() && left == block(b, from, to), "locked tones unchanged: " + from);
  }
}

void test_radius_font_and_normalize() {
  ThemeOptions o;
  o.corner_radius = 0;
  std::string qss = stylesheet_for_theme(o);
  check(block(qss, "QGroupBox {", "QGroupBox::title").find("border-radius: 0px;") != std::string::npos,
        "corner radius 0 squares group boxes");
  o.corner_radius = 16;
  qss = stylesheet_for_theme(o);
  check(qss.find("border-radius: 16px;") != std::string::npos &&
            qss.find("border-radius: 14px;") != std::string::npos,
        "corner radius 16 drives radius_md and radius_sm");

  ThemeOptions raw;
  raw.theme_id = "parchment";
  raw.colors["parchment"]["text"] = "red";
  raw.colors["parchment"]["ok"] = "#00ff00";        // locked tone: dropped
  raw.colors["nonsense"]["text"] = "#00ff00";       // unknown theme: dropped
  raw.colors["parchment"]["border"] = "AABBCC";     // normalised
  raw.corner_radius = 5;
  raw.font_family = "a;b{";
  raw.background.global.path = "relative/bg.png";
  raw.background.global.opacity = 0;
  raw.background.global.dim = 99;
  raw.background.surface_opacity = 10;
  const ThemeOptions n = normalize_theme_options(raw);
  check(n.colors.size() == 1 && n.colors.at("parchment").size() == 1 &&
            n.colors.at("parchment").at("border") == "#aabbcc",
        "normalize keeps only valid overrides of known tokens and themes");
  check(n.corner_radius == -1 && n.font_family.empty(), "bad radius and font family are dropped");
  check(n.background.global.path.empty() && n.background.global.opacity == 10 &&
            n.background.global.dim == 90 && n.background.surface_opacity == 60,
        "background values are clamped and a relative path dropped");
  check(n.background.by_theme.size() == 3, "every theme has a background layer after normalize");

  ThemeOptions x;
  ThemeOptions y;
  check(x == y, "default options are equal");
  y.colors["velvet"]["text"] = "#ffffff";
  check(x != y, "a colour override makes options differ");
  y = x;
  y.corner_radius = 8;
  check(x != y, "corner radius makes options differ");
  y = x;
  y.font_family = "Sans";
  check(x != y, "font family makes options differ");
  y = x;
  y.background.by_theme["parchment"].dim = 10;
  check(normalize_theme_options(x) != normalize_theme_options(y), "a per-theme layer makes options differ");

  check(is_valid_font_family("DejaVu Sans") && is_valid_font_family("") &&
            !is_valid_font_family("x;}QWidget{") && !is_valid_font_family("a\"b") &&
            !is_valid_font_family(std::string(129, 'a')),
        "font family charset");
  check(is_valid_background_path("") && is_valid_background_path("/var/tmp/bg.png") &&
            !is_valid_background_path("bg.png") && !is_valid_background_path("https://x") &&
            !is_valid_background_path("/x/file://y") && !is_valid_background_path("/a\nb") &&
            !is_valid_background_path("/" + std::string(4096, 'a')),
        "background path rules");
}

void test_background_stylesheet() {
  ThemeOptions o;
  o.theme_id = "obsidian";
  o.background.enabled = true;
  o.background.global.path = "/var/tmp/missing-is-fine-here.png";
  std::string qss = stylesheet_for_theme(o);
  check(qss.find("QMainWindow, QWidget {\n        background: transparent;") != std::string::npos &&
            qss.find("QStackedWidget, QScrollArea, QAbstractScrollArea { background: transparent;") !=
                std::string::npos,
        "containers turn transparent over a background image");
  check(qss.find("QDialog { background: #090e1a; }") != std::string::npos &&
            qss.find("QMenu, QToolTip { background: #0f172a; }") != std::string::npos,
        "dialogs, menus and tooltips stay solid");
  check(block(qss, "QGroupBox {", "QGroupBox::title").find("background: #0f172a;") != std::string::npos,
        "cards stay solid at card opacity 100");
  o.background.surface_opacity = 70;
  qss = stylesheet_for_theme(o);
  check(block(qss, "QGroupBox {", "QGroupBox::title").find("rgba(15, 23, 42, 178)") != std::string::npos,
        "card opacity 70 makes cards see-through");
  o.background.per_theme = true;
  check(!background_requested(o), "per-theme with no image for this theme asks for none");
  o.background.by_theme["obsidian"].path = "/var/tmp/obsidian.png";
  check(background_requested(o) && effective_background(o).path == "/var/tmp/obsidian.png",
        "per-theme uses the theme's own image");
}

void test_contrast() {
  check(std::fabs(contrast_ratio("#000000", "#ffffff") - 21.0) < 0.01, "black on white is 21:1");
  check(std::fabs(contrast_ratio("#777777", "#777777") - 1.0) < 1e-9, "same colour is 1:1");
  for (std::string_view theme : known_theme_ids()) {
    ThemeOptions o;
    o.theme_id = std::string(theme);
    bool blocking = false;
    for (const auto& c : contrast_checks(o)) blocking |= c.blocking;
    check(!blocking, std::string(theme) + " stock palette passes the contrast floor");
  }
  ThemeOptions bad;
  bad.theme_id = "velvet";
  bad.colors["velvet"]["text"] = palette_for("velvet").bg_raised;
  bool text_on_surface = false;
  for (const auto& c : contrast_checks(bad)) {
    if (c.foreground == "text" && c.background == "surface" && c.blocking) text_on_surface = true;
  }
  check(text_on_surface, "text the colour of the surface is blocked");
}

// Buttons have to stand out from the window, and selected text has to be visibly highlighted
// while staying readable.
void test_button_and_selection_contrast() {
  for (std::string_view theme : known_theme_ids()) {
    ThemeOptions o;
    o.theme_id = std::string(theme);
    const auto t = resolved_palette(o);
    const std::string id(theme);
    const auto ratio = [&t](const char* a, const char* b) {
      return t.count(a) != 0 && t.count(b) != 0 ? contrast_ratio(t.at(a), t.at(b)) : 0.0;
    };
    check(ratio("button_border", "bg") >= 3.0, id + ": button border stands out from the window");
    check(ratio("button_bg", "bg") >= 1.25, id + ": button fill is distinct from the window");
    check(ratio("button_hover", "button_bg") >= 1.12, id + ": hover is distinct from a resting button");
    check(ratio("button_text", "button_bg") >= 4.5, id + ": button text is readable");
    check(ratio("button_text", "button_hover") >= 4.5, id + ": hovered button text is readable");
    check(ratio("selection_bg", "surface_alt") >= 1.5, id + ": selected text is visible in a field");
    check(ratio("selection_text", "selection_bg") >= 4.5, id + ": selected text is readable");
    check(ratio("disabled_text", "disabled_bg") >= 2.8, id + ": disabled labels can be made out");
    for (const auto& preset : accent_presets()) {
      ThemeOptions chosen = o;
      chosen.accent_override = preset.hex;
      const auto p = resolved_palette(chosen);
      check(contrast_ratio(p.at("selection_text"), p.at("selection_bg")) >= 4.5,
            id + " with " + preset.id + ": selected text is readable");
    }
    const std::string qss = stylesheet_for_theme(o);
    check(qss.find("selection-background-color: " + t.at("selection_bg")) <
              qss.find("QStackedWidget, QScrollArea"),
          id + ": the selection colour applies to every widget, labels included");
  }
}

}  // namespace

int main() {
  test_button_and_selection_contrast();
  test_default_and_palettes();
  test_density_and_accents();
  test_stylesheet_semantics_and_compat();
  test_stock_output_unchanged();
  test_colour_overrides();
  test_radius_font_and_normalize();
  test_background_stylesheet();
  test_contrast();

  if (g_failures != 0) {
    std::cerr << "theme_tests: " << g_failures << " of " << g_checks << " checks failed\n";
    return 1;
  }
  std::cout << "theme_tests: " << g_checks << " checks passed\n";
  return 0;
}
