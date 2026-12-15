#include <cmath>
#include <iostream>
#include <limits>
#include <string>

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
  check(std::string(kDefaultThemeId) == "obsidian", "obsidian is default theme");
  check(normalize_theme_id("obsidian") == "obsidian", "obsidian id");
  check(normalize_theme_id("velvet") == "velvet", "velvet id");
  check(normalize_theme_id("parchment") == "parchment", "parchment id");
  check(normalize_theme_id("  VELVET ") == "velvet", "case-insensitive trimmed id");
  check(normalize_theme_id("unknown") == "obsidian", "unknown falls back to obsidian");
  check(normalize_theme_id("") == "obsidian", "empty falls back to obsidian");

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

  // Verify default QPushButton is neutral Secondary (@surface_alt), not filled accent.
  const std::string obs_qss = stylesheet_for_theme("obsidian");
  const size_t btn_pos = obs_qss.find("QPushButton {");
  check(btn_pos != std::string::npos, "default QPushButton rule exists");
  if (btn_pos != std::string::npos) {
    const std::string btn_block = obs_qss.substr(btn_pos, 180);
    check(btn_block.find("#162033") != std::string::npos,
          "default QPushButton uses neutral @surface_alt");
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

}  // namespace

int main() {
  test_default_and_palettes();
  test_density_and_accents();
  test_stylesheet_semantics_and_compat();

  if (g_failures != 0) {
    std::cerr << "theme_tests: " << g_failures << " of " << g_checks << " checks failed\n";
    return 1;
  }
  std::cout << "theme_tests: " << g_checks << " checks passed\n";
  return 0;
}
