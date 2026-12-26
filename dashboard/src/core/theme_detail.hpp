// Internal colour and string helpers shared by the theme*.cpp files.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>

namespace rp::dashboard {

struct ThemeOptions;

namespace detail_theme {

// A person's own colour for `token` in the open theme; empty while the theme's colour stands.
std::string override_for(const ThemeOptions& opts, const char* token);

// The application stylesheet's text, in two halves (theme_qss_controls.cpp, theme_qss_shell.cpp).
const char* qss_controls();
const char* qss_shell();

struct Rgb {
  int r = 0;
  int g = 0;
  int b = 0;
};

inline int hex_digit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
  if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
  return -1;
}

inline bool parse_hex_rgb(std::string_view hex, Rgb& out) {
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

inline std::string format_hex_rgb(Rgb c) {
  char buf[8];
  std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", std::clamp(c.r, 0, 255),
                std::clamp(c.g, 0, 255), std::clamp(c.b, 0, 255));
  return std::string(buf);
}

inline Rgb blend_rgb(Rgb a, Rgb b, double t_b) {
  const double t = std::clamp(t_b, 0.0, 1.0);
  return {
      static_cast<int>(std::llround(a.r * (1.0 - t) + b.r * t)),
      static_cast<int>(std::llround(a.g * (1.0 - t) + b.g * t)),
      static_cast<int>(std::llround(a.b * (1.0 - t) + b.b * t)),
  };
}

inline double relative_luminance(Rgb c) {
  auto chan = [](int v) {
    const double s = static_cast<double>(v) / 255.0;
    return s <= 0.03928 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4);
  };
  return 0.2126 * chan(c.r) + 0.7152 * chan(c.g) + 0.0722 * chan(c.b);
}

inline std::string replace_all(std::string haystack, std::string_view needle, std::string_view with) {
  size_t pos = 0;
  while ((pos = haystack.find(needle, pos)) != std::string::npos) {
    haystack.replace(pos, needle.size(), with);
    pos += with.size();
  }
  return haystack;
}

}  // namespace detail_theme
}  // namespace rp::dashboard
