// Terminal panes: the ANSI colours per theme, the mouse wheel and the DEC private modes.

#include "terminal_screen.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>

namespace rp::dashboard::ca_terminals {

// ---- the 16 ANSI colours per theme ----------------------------------------------------------

namespace {

// Indexes 0-7 then 8-15 (bright), tuned per theme; ca_terminals_core_tests checks every one
// against core/theme.hpp's bg_input for that theme.
const char* const kVelvetAnsi[16] = {
    "#988b82", "#ef6f62", "#6fcf7f", "#e8c25a", "#7aa2f0", "#d68ad8", "#5fc6c6", "#d9cbbd",
    "#a89a8e", "#ff8f80", "#8fe39c", "#ffd97a", "#9cbcff", "#eaa6ec", "#84dede", "#f7ede2"};
const char* const kObsidianAnsi[16] = {
    "#7f8aa0", "#f0707e", "#5fd38f", "#e6c45c", "#6f9cf5", "#c98af7", "#4fc9d6", "#cdd5e3",
    "#9ea9bd", "#ff8c98", "#85e6ab", "#ffd97a", "#93b6ff", "#dcabff", "#7adbe6", "#f2f5fa"};
// A light background: "white" and "bright white" are dark warm greys so they stay readable.
const char* const kParchmentAnsi[16] = {
    "#261911", "#b3261e", "#176b35", "#7a5600", "#2f55b0", "#9b2f9b", "#0d6670", "#5f5348",
    "#6b5d50", "#b83c2c", "#1e7d44", "#946800", "#3d62c4", "#a3369f", "#127a85", "#4a3f36"};

AnsiPalette make_palette(const char* const (&hex)[16]) {
  AnsiPalette p;
  for (int i = 0; i < 16; ++i) p.colors[i] = parse_hex_rgb(hex[i]);
  return p;
}

int hex_digit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

double channel(uint8_t v) {
  const double c = v / 255.0;
  return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

}  // namespace

Rgb parse_hex_rgb(const std::string& hex) {
  const std::string h = !hex.empty() && hex.front() == '#' ? hex.substr(1) : hex;
  if (h.size() != 6) return {};
  uint8_t out[3];
  for (int i = 0; i < 3; ++i) {
    const int hi = hex_digit(h[static_cast<std::size_t>(2 * i)]);
    const int lo = hex_digit(h[static_cast<std::size_t>(2 * i + 1)]);
    if (hi < 0 || lo < 0) return {};
    out[i] = static_cast<uint8_t>(hi * 16 + lo);
  }
  return {out[0], out[1], out[2]};
}

const AnsiPalette& ansi_palette_for(std::string_view theme_id) {
  static const AnsiPalette velvet = make_palette(kVelvetAnsi);
  static const AnsiPalette obsidian = make_palette(kObsidianAnsi);
  static const AnsiPalette parchment = make_palette(kParchmentAnsi);
  if (theme_id == "obsidian") return obsidian;
  if (theme_id == "parchment") return parchment;
  return velvet;
}

double relative_luminance(const Rgb& c) {
  return 0.2126 * channel(c.r) + 0.7152 * channel(c.g) + 0.0722 * channel(c.b);
}

double contrast_ratio(const Rgb& a, const Rgb& b) {
  const double la = relative_luminance(a);
  const double lb = relative_luminance(b);
  return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

std::optional<Rgb> cell_foreground(const Cell& cell, const AnsiPalette& palette) {
  if (cell.default_fg) return std::nullopt;
  if (cell.default_bg && cell.fg_index >= 0 && cell.fg_index < 16) return palette.colors[cell.fg_index];
  return cell.fg;
}

// ---- the mouse wheel ----------------------------------------------------------------------

WheelAction wheel_action(const WheelInput& in) {
  if (!in.focused) return WheelAction::kIgnore;
  // Grok's Ratatui viewport honours arrow keys even when it ignores mouse CSI (React's note).
  if (in.session_id.rfind("harness-terminal:grok:", 0) == 0) return WheelAction::kArrowKeys;
  if (in.mouse_reporting) return in.can_report_mouse ? WheelAction::kMouseReport : WheelAction::kArrowKeys;
  if (in.alt_screen) return WheelAction::kArrowKeys;
  return WheelAction::kScrollback;
}

int wheel_delta_y(int angle_delta_y) {
  return static_cast<int>(std::lround(-angle_delta_y * 100.0 / 120.0));
}

int wheel_steps(int delta_y) {
  const long steps = std::lround(std::abs(delta_y) / 30.0);
  return static_cast<int>(std::clamp<long>(steps == 0 ? 1 : steps, 1, 12));
}

std::string wheel_arrow_bytes(int delta_y) {
  const std::string one = delta_y < 0 ? "\x1b[A" : "\x1b[B";
  std::string out;
  for (int i = 0; i < wheel_steps(delta_y); ++i) out += one;
  return out;
}

int wheel_notches(int angle_delta_y) {
  return std::clamp(std::abs(angle_delta_y) / 120, 1, 12);
}

int wheel_scroll_lines(int angle_delta_y) { return angle_delta_y / 40; }

void apply_dec_private_modes(const std::string& chunk, DecModes& modes) {
  // CSI ? <digits and ;> h|l, as React's /\x1b\[\?([\d;]+)([hl])/g.
  for (std::size_t i = 0; (i = chunk.find("\x1b[?", i)) != std::string::npos;) {
    std::size_t j = i + 3;
    while (j < chunk.size() && (std::isdigit(static_cast<unsigned char>(chunk[j])) || chunk[j] == ';')) ++j;
    if (j == i + 3 || j >= chunk.size() || (chunk[j] != 'h' && chunk[j] != 'l')) {
      i += 3;
      continue;
    }
    const bool on = chunk[j] == 'h';
    std::size_t start = i + 3;
    while (start <= j) {
      std::size_t end = chunk.find(';', start);
      if (end == std::string::npos || end > j) end = j;
      const std::string mode = chunk.substr(start, end - start);
      if (mode == "1000" || mode == "1002" || mode == "1003" || mode == "1006" || mode == "1015" ||
          mode == "1016") {
        modes.mouse = on;
      }
      if (mode == "1049" || mode == "1047" || mode == "47") modes.alt = on;
      start = end + 1;
    }
    i = j + 1;
  }
}

}  // namespace rp::dashboard::ca_terminals
