#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <regex>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core/agent_colors.hpp"
#include "core/theme.hpp"
#include "core/theme_detail.hpp"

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

// FNV-1a of stylesheet_for_theme() for the stock themes (last regenerated for the label
// tones, image placeholders and Review cells). With every option at its default the output must stay byte-identical.
void test_stock_output_unchanged() {
  struct Golden {
    const char* theme;
    int density;
    const char* accent;
    double scale;
    uint64_t hash;
  };
  static const Golden kGolden[] = {
      {"obsidian", 0, "", 1.0, 0x4f6790a82beae06fULL},
      {"obsidian", 0, "", 1.2, 0x2f0006d7672dfc6dULL},
      {"obsidian", 0, "#10b981", 1.0, 0x62f53ff83374df66ULL},
      {"obsidian", 0, "#10b981", 1.2, 0x8e3bfff4b47bdb38ULL},
      {"obsidian", 0, "#123456", 1.0, 0x0ad55e2d84d62cc5ULL},
      {"obsidian", 0, "#123456", 1.2, 0xf2b758468ebac90bULL},
      {"obsidian", 1, "", 1.0, 0x59a370c5822f7542ULL},
      {"obsidian", 1, "", 1.2, 0xaedd6b1f89a12eaaULL},
      {"obsidian", 1, "#10b981", 1.0, 0xd975aae8b0679629ULL},
      {"obsidian", 1, "#10b981", 1.2, 0xf94fe5ca2cee1ffdULL},
      {"obsidian", 1, "#123456", 1.0, 0xa4b0d0f1cb53e4aeULL},
      {"obsidian", 1, "#123456", 1.2, 0x5f73c58febc77d62ULL},
      {"obsidian", 2, "", 1.0, 0xb8c1e840f9785824ULL},
      {"obsidian", 2, "", 1.2, 0x398e0d81dc61b050ULL},
      {"obsidian", 2, "#10b981", 1.0, 0x03fdc6801f798b3bULL},
      {"obsidian", 2, "#10b981", 1.2, 0xfc7d539706b18dd3ULL},
      {"obsidian", 2, "#123456", 1.0, 0x4f7a7e8853c23298ULL},
      {"obsidian", 2, "#123456", 1.2, 0x00b07455bbb3c934ULL},
      {"velvet", 0, "", 1.0, 0x253c189704409044ULL},
      {"velvet", 0, "", 1.2, 0x2c1b39b621592e0aULL},
      {"velvet", 0, "#10b981", 1.0, 0x509f2061eb9cb2baULL},
      {"velvet", 0, "#10b981", 1.2, 0x0f2fe7460f2c2138ULL},
      {"velvet", 0, "#123456", 1.0, 0xaca85dddd50e603cULL},
      {"velvet", 0, "#123456", 1.2, 0xaae8e0079b90a256ULL},
      {"velvet", 1, "", 1.0, 0xe2268060835e0b21ULL},
      {"velvet", 1, "", 1.2, 0x65c9d2f532fdfe49ULL},
      {"velvet", 1, "#10b981", 1.0, 0x04aeb0a9f9f6f77bULL},
      {"velvet", 1, "#10b981", 1.2, 0x31408af3e69eeaefULL},
      {"velvet", 1, "#123456", 1.0, 0x8ba4cf2e62bd697bULL},
      {"velvet", 1, "#123456", 1.2, 0x68cfde49edc773a3ULL},
      {"velvet", 2, "", 1.0, 0xe5446b3211196711ULL},
      {"velvet", 2, "", 1.2, 0xcebe3055f4be5165ULL},
      {"velvet", 2, "#10b981", 1.0, 0xd1a415da659c132dULL},
      {"velvet", 2, "#10b981", 1.2, 0x076500ce4998a689ULL},
      {"velvet", 2, "#123456", 1.0, 0xa2c7339d96798909ULL},
      {"velvet", 2, "#123456", 1.2, 0x9a16c0f7e31be9c5ULL},
      {"parchment", 0, "", 1.0, 0x975f25e550554becULL},
      {"parchment", 0, "", 1.2, 0x737eced58b79825aULL},
      {"parchment", 0, "#10b981", 1.0, 0x4a075c41bc5bce06ULL},
      {"parchment", 0, "#10b981", 1.2, 0x3a67f4b67419dac0ULL},
      {"parchment", 0, "#123456", 1.0, 0xb131c3553291bf8cULL},
      {"parchment", 0, "#123456", 1.2, 0xfac9772a1a7adaaaULL},
      {"parchment", 1, "", 1.0, 0x2c70d8dc4b3fc999ULL},
      {"parchment", 1, "", 1.2, 0x998f2cf1899fc8b5ULL},
      {"parchment", 1, "#10b981", 1.0, 0xe69ca9990cac6effULL},
      {"parchment", 1, "#10b981", 1.2, 0x4005c07f0d157f03ULL},
      {"parchment", 1, "#123456", 1.0, 0x5f918d61f55ca6afULL},
      {"parchment", 1, "#123456", 1.2, 0xe85893ba303f0637ULL},
      {"parchment", 2, "", 1.0, 0x6ec096f6488a7e1bULL},
      {"parchment", 2, "", 1.2, 0x8659ae9a157b768bULL},
      {"parchment", 2, "#10b981", 1.0, 0xec9dcfbc4d977409ULL},
      {"parchment", 2, "#10b981", 1.2, 0x1047a853ac032d41ULL},
      {"parchment", 2, "#123456", 1.0, 0xbfabfcf838fa60bbULL},
      {"parchment", 2, "#123456", 1.2, 0x8591eac3264b8533ULL},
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

// Text in a status colour is drawn on the window, on cards, in tables and lists, on its own
// chip and on a row washed with a status colour. All of it has to stay readable.
void test_status_text_contrast() {
  const std::vector<std::string> tones = {"text", "text_secondary", "muted", "ok",
                                          "warn", "error",          "info",  "est"};
  for (std::string_view theme : known_theme_ids()) {
    ThemeOptions o;
    o.theme_id = std::string(theme);
    const auto t = resolved_palette(o);
    const auto readable = [&](const std::string& tone, const std::string& hex, const std::string& where) {
      const double ratio = contrast_ratio(t.at(tone), hex);
      check(ratio >= kContrastFloor,
            std::string(theme) + ": " + tone + " on " + where + " is " + std::to_string(ratio) + ":1");
    };
    for (const auto& tone : tones) {
      for (const char* ground : {"bg", "surface", "surface_alt"}) readable(tone, t.at(ground), ground);
    }
    for (const char* chip : {"ok", "warn", "error", "info"}) {
      readable(chip, t.at(std::string(chip) + "_bg"), std::string("its ") + chip + " chip");
    }
    detail_theme::Rgb table{};
    detail_theme::parse_hex_rgb(t.at("surface_alt"), table);
    for (const char* tint : {"ok", "warn", "error", "info", "est", "text_secondary", "muted"}) {
      detail_theme::Rgb wash{};
      detail_theme::parse_hex_rgb(t.at(tint), wash);
      const auto row = detail_theme::format_hex_rgb(detail_theme::blend_rgb(table, wash, kRowTintAlpha / 255.0));
      for (const auto& tone : tones) readable(tone, row, std::string("a row tinted ") + tint);
    }
  }
}

// ---------------------------------------------------------------------------
// Literal colours in screen sources. A screen takes its colours from the theme
// (ui/theme/theme_colors.hpp, or a rule in core/theme_stylesheet.cpp), so a colour written in
// one of these folders fails here unless it is on the list below.
// ---------------------------------------------------------------------------

const char* const kThemedFolders[] = {"research", "private_catalog", "library", "review",
                                      "curate",   "editor",          "gallery", "media",
                                      "inspect",  "training",        "ca_settings", "crawl"};

struct LiteralException {
  const char* file;    // under src/screens/
  const char* source;  // part of the line
  const char* reason;
};

// Colours that are data, or are drawn over someone's image, and the one issue number that looks
// like a colour. Keep this list short. The scan does not see bytes written straight into an
// image's pixels, such as the padding in inspect_model.cpp.
const LiteralException kLiteralExceptions[] = {
    {"research/benchlab/bench_inspect.cpp", "kChannelColours[kChannels] = {",
     "the red, green and blue curves of the channel plot"},
    {"research/benchlab/bench_inspect.cpp", "QColor(200, 200, 200), QColor(240, 200, 80)};",
     "the alpha and luma curves of the channel plot"},
    {"research/benchlab/bench_inspect.cpp", "const QColor kPlotGround(",
     "the dark ground those curves need in every theme"},
    {"research/benchlab/bench_inspect.cpp", "p.setPen(QColor(255, 255, 255, 40));",
     "the pixel grid over the magnified image"},
    {"research/benchlab/bench_inspect.cpp", "QColor(\"#ffcc00\")",
     "the marker and crosshair over the image"},
    {"research/benchlab/bench_annotate.cpp", "p.setBrush(QColor(11, 14, 19, 215));",
     "the plate behind a label drawn over the image"},
    {"research/benchlab/bench_annotate.cpp", "draw(shape, draft_, QColor(\"#ffffff\")",
     "the shape being drawn over the image"},
    {"research/benchlab/bench_annotate_model.cpp", "static const uint32_t palette[] = {0xE69F00,",
     "the colours that tell annotation labels apart, drawn over the image"},
    {"research/benchlab/bench_annotate_model.cpp", "0xCC79A7, 0xFFFFFF,", "the rest of those label colours"},
    {"research/benchlab/bench_pixels.cpp", "static const double stops[9][3] = {",
     "the inferno colour map of the difference heatmap"},
    {"research/benchlab/bench_pixels.cpp", "{227, 89, 51},", "the rest of that colour map"},
    {"research/graphs/research_graph_editor_detail.hpp", "case NodeCategory::",
     "a node's category, the same colour in every theme"},
    {"research/graphs/research_graph_editor_detail.hpp", "return QColor(0x80, 0x80, 0x80);",
     "a node with no known category"},
    {"private_catalog/library_editor.cpp", "cover.fill(Qt::white);",
     "the paper under a transparent cover image, saved with the image"},
    {"review/review_screen_viewer.cpp", "needs the #217 Extract player target",
     "an issue number, not a colour"},
};

// `code` is the source without comments and with string contents blanked; `text` is only the
// string contents, without escapes. Both keep every line and column.
struct SourceViews {
  std::string code;
  std::string text;
  std::vector<std::pair<size_t, size_t>> strings;  // where each string's contents begin and end
};

// The ' in 1'000 or 0xFF'FF, not the one that opens a character.
bool is_digit_separator(const std::string& source, size_t quote) {
  size_t start = quote;
  while (start > 0 && (std::isalnum(static_cast<unsigned char>(source[start - 1])) != 0 || source[start - 1] == '\'')) {
    --start;
  }
  return start < quote && std::isdigit(static_cast<unsigned char>(source[start])) != 0;
}

SourceViews split_source(const std::string& source) {
  SourceViews out{source, source, {}};
  enum class In { Code, LineComment, BlockComment, String, Char, Raw } in = In::Code;
  std::string raw_end;
  const auto blank = [](std::string& s, size_t i) {
    if (s[i] != '\n') s[i] = ' ';
  };
  for (size_t i = 0; i < source.size(); ++i) {
    const char c = source[i];
    const char next = i + 1 < source.size() ? source[i + 1] : '\0';
    switch (in) {
      case In::Code:
        blank(out.text, i);
        if (c == '/' && next == '/') {
          in = In::LineComment;
          blank(out.code, i);
        } else if (c == '/' && next == '*') {
          in = In::BlockComment;
          blank(out.code, i);
        } else if (c == '"') {
          in = In::String;
          size_t begin = i + 1;
          if (i > 0 && source[i - 1] == 'R') {
            const size_t open = source.find('(', i);
            if (open != std::string::npos) {
              raw_end = ")" + source.substr(i + 1, open - i - 1) + "\"";
              in = In::Raw;
              begin = open + 1;
            }
          }
          out.strings.emplace_back(begin, source.size());
        } else if (c == '\'' && !is_digit_separator(source, i)) {
          in = In::Char;
        }
        break;
      case In::LineComment:
        blank(out.code, i);
        blank(out.text, i);
        if (c == '\n') in = In::Code;
        break;
      case In::BlockComment:
        blank(out.code, i);
        blank(out.text, i);
        if (c == '/' && source[i - 1] == '*') in = In::Code;
        break;
      case In::String:
      case In::Char: {
        const char quote = in == In::String ? '"' : '\'';
        if (c == '\\') {
          for (const size_t end = std::min(i + 2, source.size()); i < end; ++i) {
            blank(out.code, i);
            blank(out.text, i);
          }
          --i;
        } else if (c == quote) {
          blank(out.text, i);
          if (in == In::String) out.strings.back().second = i;
          in = In::Code;
        } else {
          blank(out.code, i);
        }
        break;
      }
      case In::Raw:
        if (source.compare(i, raw_end.size(), raw_end) == 0) {
          out.strings.back().second = i;
          for (const size_t end = i + raw_end.size() - 1; i < end; ++i) blank(out.code, i);
          blank(out.text, i);
          in = In::Code;
        } else {
          blank(out.code, i);
        }
        break;
    }
  }
  return out;
}

std::vector<std::string> lines_of(const std::string& text) {
  std::vector<std::string> out(1);
  for (const char c : text) {
    if (c == '\n') {
      out.emplace_back();
    } else {
      out.back().push_back(c);
    }
  }
  return out;
}

// The colour names Qt style sheets know. "transparent" is not one: it shows what is behind.
const std::set<std::string>& colour_names() {
  static const std::set<std::string> kNames = {
      "aliceblue", "antiquewhite", "aqua", "aquamarine", "azure", "beige", "bisque", "black",
      "blanchedalmond", "blue", "blueviolet", "brown", "burlywood", "cadetblue", "chartreuse",
      "chocolate", "coral", "cornflowerblue", "cornsilk", "crimson", "cyan", "darkblue", "darkcyan",
      "darkgoldenrod", "darkgray", "darkgreen", "darkgrey", "darkkhaki", "darkmagenta",
      "darkolivegreen", "darkorange", "darkorchid", "darkred", "darksalmon", "darkseagreen",
      "darkslateblue", "darkslategray", "darkslategrey", "darkturquoise", "darkviolet", "deeppink",
      "deepskyblue", "dimgray", "dimgrey", "dodgerblue", "firebrick", "floralwhite", "forestgreen",
      "fuchsia", "gainsboro", "ghostwhite", "gold", "goldenrod", "gray", "green", "greenyellow",
      "grey", "honeydew", "hotpink", "indianred", "indigo", "ivory", "khaki", "lavender",
      "lavenderblush", "lawngreen", "lemonchiffon", "lightblue", "lightcoral", "lightcyan",
      "lightgoldenrodyellow", "lightgray", "lightgreen", "lightgrey", "lightpink", "lightsalmon",
      "lightseagreen", "lightskyblue", "lightslategray", "lightslategrey", "lightsteelblue",
      "lightyellow", "lime", "limegreen", "linen", "magenta", "maroon", "mediumaquamarine",
      "mediumblue", "mediumorchid", "mediumpurple", "mediumseagreen", "mediumslateblue",
      "mediumspringgreen", "mediumturquoise", "mediumvioletred", "midnightblue", "mintcream",
      "mistyrose", "moccasin", "navajowhite", "navy", "oldlace", "olive", "olivedrab", "orange",
      "orangered", "orchid", "palegoldenrod", "palegreen", "paleturquoise", "palevioletred",
      "papayawhip", "peachpuff", "peru", "pink", "plum", "powderblue", "purple", "red", "rosybrown",
      "royalblue", "saddlebrown", "salmon", "sandybrown", "seagreen", "seashell", "sienna", "silver",
      "skyblue", "slateblue", "slategray", "slategrey", "snow", "springgreen", "steelblue", "tan",
      "teal", "thistle", "tomato", "turquoise", "violet", "wheat", "white", "whitesmoke", "yellow",
      "yellowgreen"};
  return kNames;
}

struct LiteralHit {
  size_t line = 0;  // 0-based
  std::string what;
};

// Text that is one string to the program: "color: " "red", or "color: " + QString("red").
struct JoinedText {
  std::string text;
  std::vector<size_t> at;  // the place of each character in the source
};

std::vector<JoinedText> joined_strings(const SourceViews& views) {
  // What is left between two such strings, without its spaces.
  static const std::regex kJoin(R"re("(?:\)*(?:\+|%|<<)(?:Q\w+[({])?)?(?:u8|[uUL])?R?")re");
  std::vector<JoinedText> out;
  size_t last_end = 0;
  for (const auto& [begin, end] : views.strings) {
    std::string between;
    for (size_t i = last_end; i < begin && between.size() < 64; ++i) {
      if (std::isspace(static_cast<unsigned char>(views.code[i])) == 0) between.push_back(views.code[i]);
    }
    if (out.empty() || !std::regex_match(between, kJoin)) out.emplace_back();
    out.back().text += views.text.substr(begin, end - begin);
    for (size_t i = begin; i < end; ++i) out.back().at.push_back(i);
    last_end = end;
  }
  return out;
}

// Whether all of a string is a colour's name: any "red", and "Red" or "dark red", which Qt also
// takes, where the statement so far sets a colour.
bool is_colour_name(const SourceViews& views, size_t begin, size_t end) {
  std::string name;
  bool plain = true;
  for (size_t i = begin; i < end; ++i) {
    const auto c = static_cast<unsigned char>(views.text[i]);
    if (std::islower(c) == 0) plain = false;
    if (std::isspace(c) == 0) name.push_back(static_cast<char>(std::tolower(c)));
  }
  if (colour_names().count(name) == 0) return false;
  if (plain) return true;
  static const std::regex kSetsColour(
      R"re((?:[Cc]olou?r|Pen|Brush|[Ff]oreground|[Bb]ackground|[Pp]alette|fill)\w*\s*(?:\w+\s*)?[({=])re");
  const size_t start = begin > 0 ? views.code.find_last_of(";{}", begin - 1) : std::string::npos;
  const size_t from = start == std::string::npos ? 0 : start + 1;
  return std::regex_search(views.code.substr(from, begin - from), kSetsColour);
}

std::vector<LiteralHit> literal_colours(const std::string& source) {
  const SourceViews views = split_source(source);
  const auto code = lines_of(views.code);
  // In code, each with text to look for first: the patterns are slow. The value may be wrapped
  // (QColor(QStringLiteral("red"))) or start on the next line.
  static const std::pair<const char*, std::regex> kInCode[] = {
      {"QColor", std::regex(R"re(\bQColor\s*(?:\w+\s*)?(?:\[\w*\]\s*)?(?:=\s*)?[({]?\s*(?:Q\w+\s*\(\s*)?["0-9])re")},
      {"Qt::", std::regex(R"re(\bQt::(?:GlobalColor::)?(?:white|black|red|green|blue|cyan|magenta|yellow|gray|lightGray|darkRed|darkGreen|darkBlue|darkCyan|darkMagenta|darkYellow|darkGray|color0|color1)\b)re")},
      {"QColor", std::regex(R"re(\bQColorConstants\b)re")},
      {"qRgb", std::regex(R"re(\bqRgba?(?:64)?\s*\(\s*[0-9])re")},
      {"QColor", std::regex(R"re(\bQColor::from\w+\s*\(\s*(?:Q\w+\s*\(\s*)?["0-9.])re")},
      {"set", std::regex(R"re((?:\.|->)set(?:Rgba?|RgbF|Hsva?|HsvF|Hsla?|HslF|Cmyka?|CmykF|NamedColor)\s*\(\s*["0-9.])re")},
      {"0", std::regex(R"re(\b0[xX](?:'?[0-9a-fA-F]){6}(?:(?:'?[0-9a-fA-F]){2})?[uUlL]*(?![\w']))re")},
      {"{", std::regex(R"re(\{(?:\s*[0-9]{1,3}\s*,){2}\s*[0-9]{1,3}\s*\}\s*,\s*\{(?:\s*[0-9]{1,3}\s*,){2}\s*[0-9]{1,3}\s*\})re")},  // {r, g, b} rows
      // {r, g, b} or {r, g, b, a} where only a colour fits, or returned
      {"{", std::regex(R"re((?:\breturn|\bset(?:Pen|Brush|Color)\s*\((?:[\w:]+\s*,\s*)*|\bsetColorAt\s*\([^,{]*,)\s*\{(?:\s*[0-9]{1,3}\s*,){2,3}\s*[0-9]{1,3}\s*\})re")},
  };
  // In a string: #rgb to #rrrrggggbbbb, the colour functions, and the desktop's own palette,
  // which a style sheet reads instead of the theme.
  static const std::regex kHex(
      R"re(#(?:[0-9a-fA-F]{12}|[0-9a-fA-F]{9}|[0-9a-fA-F]{8}|[0-9a-fA-F]{6}|[0-9a-fA-F]{4}|[0-9a-fA-F]{3})(?![0-9a-zA-Z_]))re");
  static const std::regex kFunction(R"re(\b(?:(?:rgb|hsv|hsl)a?\s*\(\s*[0-9]|palette\(\w))re");
  static const std::regex kProperty(
      R"re((?:^|[^\w-])(?:[a-z-]*color|background|border(?:-(?:top|right|bottom|left))?|outline|stop)\s*[:=])re");
  static const std::regex kLineStyle(R"re(\b(?:solid|dashed|dotted|double|groove|ridge|inset|outset)\s+([a-z]+)\b)re");

  std::vector<LiteralHit> hits;
  for (size_t i = 0; i < code.size(); ++i) {
    const std::string joined = i + 1 < code.size() ? code[i] + " " + code[i + 1] : code[i];
    for (const auto& [hint, pattern] : kInCode) {
      if (code[i].find(hint) == std::string::npos) continue;
      for (std::sregex_iterator it(joined.begin(), joined.end(), pattern), end; it != end; ++it) {
        if (static_cast<size_t>(it->position()) < code[i].size()) hits.push_back({i, it->str()});
      }
    }
  }

  const auto line_at = [&source](size_t at) {
    return static_cast<size_t>(std::count(source.begin(), source.begin() + static_cast<std::ptrdiff_t>(at), '\n'));
  };
  for (const auto& [begin, end] : views.strings) {
    if (is_colour_name(views, begin, end)) hits.push_back({line_at(begin), source.substr(begin, end - begin)});
  }
  for (auto& [s, at] : joined_strings(views)) {
    if (s.find_first_of("#(:= ") == std::string::npos) continue;
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const auto hit = [&, &places = at](size_t position, const std::string& what) {
      hits.push_back({line_at(places[position]), what});
    };
    for (const auto* pattern : {&kHex, &kFunction}) {
      for (std::sregex_iterator it(s.begin(), s.end(), *pattern), last; it != last; ++it) {
        if (it->position() > 0 && s[static_cast<size_t>(it->position()) - 1] == '&') continue;  // "&#160;" is a character
        hit(static_cast<size_t>(it->position()), it->str());
      }
    }
    for (std::sregex_iterator it(s.begin(), s.end(), kLineStyle), last; it != last; ++it) {
      if (colour_names().count(it->str(1)) != 0) hit(static_cast<size_t>(it->position(1)), it->str(1));
    }
    for (std::sregex_iterator it(s.begin(), s.end(), kProperty), last; it != last; ++it) {
      std::string word;
      for (size_t k = static_cast<size_t>(it->position() + it->length()); k <= s.size(); ++k) {
        const char c = k < s.size() ? s[k] : ';';
        if (std::isalpha(static_cast<unsigned char>(c)) != 0) {
          word.push_back(c);
          continue;
        }
        if (colour_names().count(word) != 0) hit(k - word.size(), word);
        word.clear();
        if (c == ';' || c == '}' || c == '>') break;
      }
    }
  }
  return hits;
}

void test_literal_scan_finds_every_form() {
  for (const char* line : {
           R"x(l->setStyleSheet("color: #abc;");)x",
           R"x(l->setStyleSheet("color:#123;");)x",
           R"x(l->setStyleSheet("border: 1px solid #456;");)x",
           R"x(l->setStyleSheet(QStringLiteral("background: #8f9bb3"));)x",
           R"x(l->setStyleSheet("background: #aa8f9bb3");)x",
           R"x(const char* kTone = "#26a65b";)x",
           R"x(l->setStyleSheet("background: rgb(1, 2, 3);");)x",
           R"x(l->setStyleSheet("background: rgba(127,127,127,0.12);");)x",
           R"x(l->setStyleSheet("background: hsl(120, 50%, 50%);");)x",
           R"x(l->setStyleSheet("color: palette(text);");)x",
           R"x(l->setStyleSheet("color:white; padding: 1px");)x",
           R"x(l->setStyleSheet("border: 1px dashed Red");)x",
           R"x(l->setStyleSheet("selection-background-color: teal");)x",
           R"x(l->setStyleSheet("background: qlineargradient(x1:0, stop:0 navy, stop:1 transparent)");)x",
           R"x(l->setText("<span style='color:orange'>x</span>");)x",
           R"x(l->setText("<font color=red>x</font>");)x",
           R"x(p.setPen(QColor(1, 2, 3));)x",
           R"x(p.setPen(QColor{0x01, 0x02, 0x03});)x",
           R"x(p.setPen(QColor("red"));)x",
           R"x(p.setPen(QColor(QStringLiteral("red")));)x",
           R"x(const QColor ground(11, 14, 19);)x",
           R"x(QColor ground = "red";)x",
           "p.setPen(QColor(\n    1, 2, 3));",
           R"x(p.setPen(QColor::fromRgb(1, 2, 3));)x",
           R"x(c.setRgb(1, 2, 3);)x",
           R"x(image.setPixel(0, 0, qRgb(1, 2, 3));)x",
           R"x(p.setPen(Qt::red);)x",
           R"x(p.setPen(Qt::GlobalColor::darkCyan);)x",
           R"x(p.setPen(QColorConstants::Svg::teal);)x",
           R"x(const char* kTone = "#333";)x",
           R"x(l->setStyleSheet("background: qlineargradient(x1:0, stop:0 #333, stop:1 #444)");)x",
           R"x(const char* kFrame = "1px solid #333";)x",
           R"x(const char* kFrame = "1px solid red";)x",
           R"x(l->setStyleSheet("COLOR: Red");)x",
           "l->setStyleSheet(\"font-weight: bold; color: \"\n    \"red;\");",
           "l->setStyleSheet(\"color:\"  // why\n    R\"(red;)\");",
           R"x(l->setStyleSheet(QStringLiteral("color: ") + QStringLiteral("red;"));)x",
           "l->setStyleSheet(R\"(QLabel { color:\n  red; })\");",
           R"x(l->setStyleSheet(QString("color: %1").arg("red"));)x",
           R"x(pen.setColor("red");)x",
           R"x(palette.setColor(QPalette::Window, "Dark Red");)x",
           R"x(p.setBrush(QStringLiteral("teal"));)x",
           R"x(const QPen pen("red", 2);)x",
           R"x(const char* tone = failed ? "red" : "green";)x",
           R"x(const uint32_t kTone = 0xE69F00;)x",
           R"x(const QRgb kTone = 0xFF'E6'9F'00u;)x",
           "const int kMap[2][3] = {{0, 0, 4},\n    {31, 12, 72}};",
           R"x(p.setPen(QColor::fromRgbF(.5f, 0, 0));)x",
           R"x(if (c == u'"') p.setPen(QColor("#ffcc00"));)x",
           R"x(QColor tone() { return {38, 166, 91}; })x",
           R"x(p.setPen({38, 166, 91});)x",
           R"x(p.setBrush({38, 166, 91, 128});)x",
           R"x(palette.setColor(QPalette::Window, {38, 166, 91});)x",
           R"x(gradient.setColorAt(0.5, {38, 166, 91});)x",
       }) {
    check(!literal_colours(line).empty(), std::string("the scan finds ") + line);
  }
  for (const char* line : {
           "// the Library screen (#222)",
           "/* color: red; #aabbcc */ int x = 1'000;",
           R"x(l->setStyleSheet("background: transparent; border: none;");)x",
           R"x(l->setStyleSheet(QStringLiteral("color: %1;").arg(c.name()));)x",
           R"x(l->setText("<span style='color:@warn'>red channel</span>");)x",
           R"x(navigate("#/review?library=concepts");)x",
           R"x(p.fillRect(r, QColor(mix(s.r), mix(s.g), mix(s.b)));)x",
           R"x(inline QColor row_tint(const QWidget* widget);)x",
           R"x(image.fill(Qt::transparent);)x",
           R"x(tr("The red and blue channels");)x",
           R"x(channel->addItem(tr("Red"), 1);)x",
           R"x(p.setPen(theme_color(this, "warn"));)x",
           R"x(log("text color: ", "red flag");)x",
           R"x(const QColor c((rgb >> 16) & 0xff, (rgb >> 8) & 0xff, rgb & 0xff);)x",
           R"x(for (int quality : {86, 72, 52, 32}) save(quality);)x",
           R"x(splitter->setSizes({200, 260, 520});)x",
           R"x(l->setText("Keep&#160;both &#8211; 3");)x",
       }) {
    const auto hits = literal_colours(line);
    check(hits.empty(), std::string("the scan leaves alone ") + line + (hits.empty() ? "" : " but found " + hits[0].what));
  }
  const auto split = literal_colours("f(\"color: \"\n  \"red;\");");
  check(split.size() == 1 && split[0].line == 1, "a colour is reported on the line it is written on");
}

void test_screens_have_no_literal_colours() {
  namespace fs = std::filesystem;
  const fs::path root = DASHBOARD_SCREENS_DIR;
  std::vector<int> used(std::size(kLiteralExceptions), 0);
  int files = 0;
  for (const char* folder : kThemedFolders) {
    check(fs::is_directory(root / folder), std::string("screen folder exists: ") + folder);
    if (!fs::is_directory(root / folder)) continue;
    for (const auto& entry : fs::recursive_directory_iterator(root / folder)) {
      const auto extension = entry.path().extension();
      if (extension != ".cpp" && extension != ".hpp" && extension != ".h") continue;
      ++files;
      std::ifstream in(entry.path(), std::ios::binary);
      const std::string source{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
      const std::string file = fs::relative(entry.path(), root).generic_string();
      const auto lines = lines_of(source);
      for (const auto& hit : literal_colours(source)) {
        bool listed = false;
        for (size_t i = 0; i < std::size(kLiteralExceptions); ++i) {
          const auto& exception = kLiteralExceptions[i];
          if (file == exception.file && lines[hit.line].find(exception.source) != std::string::npos) {
            listed = true;
            ++used[i];
          }
        }
        check(listed, file + ":" + std::to_string(hit.line + 1) + ": literal colour " + hit.what +
                          "; use a theme token (ui/theme/theme_colors.hpp), or list it in kLiteralExceptions if it is data");
      }
    }
  }
  check(files > 100, "the scan read the screen sources (" + std::to_string(files) + " files)");
  for (size_t i = 0; i < used.size(); ++i) {
    check(used[i] > 0, std::string("the exception is still needed: ") + kLiteralExceptions[i].file + ", " +
                           kLiteralExceptions[i].reason);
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
  test_status_text_contrast();
  test_literal_scan_finds_every_form();
  test_screens_have_no_literal_colours();

  if (g_failures != 0) {
    std::cerr << "theme_tests: " << g_failures << " of " << g_checks << " checks failed\n";
    return 1;
  }
  std::cout << "theme_tests: " << g_checks << " checks passed\n";
  return 0;
}
