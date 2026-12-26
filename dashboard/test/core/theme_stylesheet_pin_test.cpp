// The application stylesheet, byte for byte, for the options theme_test's own table leaves
// out: a chosen corner radius, the ends of the text scale, a background image and a colour
// set of one's own. (The font family is set on the application, not in the sheet.) A change
// that is meant to move no pixel (a split of theme_stylesheet.cpp, sizes read from one table)
// must leave every row alone; a change that is meant to be seen is made here too, by printing
// the table again:
//
//   THEME_PIN_DUMP=1 build/debug/theme_stylesheet_pin_tests
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <iterator>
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

uint64_t fnv1a(const std::string& text, uint64_t hash = 1469598103934665603ULL) {
  for (const unsigned char c : text) {
    hash ^= c;
    hash *= 1099511628211ULL;
  }
  return hash;
}

constexpr const char* kThemes[] = {"obsidian", "velvet", "parchment"};
constexpr UiDensity kDensities[] = {UiDensity::Compact, UiDensity::Comfortable, UiDensity::Spacious};
constexpr double kScales[] = {0.85, 1.0, 1.5, 2.0};

// Every density and text scale, one sheet after another.
uint64_t sweep(ThemeOptions options) {
  uint64_t hash = 1469598103934665603ULL;
  for (const UiDensity density : kDensities) {
    for (const double scale : kScales) {
      options.density = density;
      options.font_scale = scale;
      hash = fnv1a(stylesheet_for_theme(options), hash);
    }
  }
  return hash;
}

ThemeOptions with_radius(const char* theme, int radius) {
  ThemeOptions o;
  o.theme_id = theme;
  o.corner_radius = radius;
  return o;
}

ThemeOptions with_background(const char* theme) {
  ThemeOptions o;
  o.theme_id = theme;
  o.background.enabled = true;
  o.background.global.path = "/var/tmp/pinned-background.png";
  o.background.surface_opacity = 70;
  return o;
}

// Every colour a person may choose, each set to a value of its own.
ThemeOptions with_own_colours(const char* theme) {
  ThemeOptions o;
  o.theme_id = theme;
  int n = 0;
  for (const auto& token : color_tokens()) {
    char hex[32];  // room for any int, so the compiler need not trust the arithmetic
    std::snprintf(hex, sizeof(hex), "#%02x%02x%02x", 0x20 + 7 * n, 0x90 - 5 * n, 0x40 + 3 * n);
    o.colors[theme][token.id] = hex;
    ++n;
  }
  return o;
}

struct Pin {
  const char* theme;
  const char* what;
  uint64_t hash;
};

// Recorded on 2026-12-26, before the sizes moved into one table.
const Pin kPins[] = {
    {"obsidian", "radius 0", 0x6f3ea475b024a803ULL},
    {"obsidian", "radius 4", 0x0739dec61faef52fULL},
    {"obsidian", "radius 8", 0xa54c1c72fd39d017ULL},
    {"obsidian", "radius 12", 0x1f0af36c5dcfe4b5ULL},
    {"obsidian", "radius 16", 0x10518f0123c0fb35ULL},
    {"obsidian", "background image", 0x862d904ededa2b37ULL},
    {"obsidian", "own colours", 0x76279d292b07a075ULL},
    {"velvet", "radius 0", 0x4c979f9d8ce88739ULL},
    {"velvet", "radius 4", 0xdbf474e41c1440e1ULL},
    {"velvet", "radius 8", 0x4c70037c152e8189ULL},
    {"velvet", "radius 12", 0x4eaade18aeed9fe7ULL},
    {"velvet", "radius 16", 0xa37c914b02bc7e27ULL},
    {"velvet", "background image", 0xf232ed1d4f2c735fULL},
    {"velvet", "own colours", 0x7641a40d7d411d47ULL},
    {"parchment", "radius 0", 0xaa64bf32b732dd6bULL},
    {"parchment", "radius 4", 0x560e0c223b9e2b57ULL},
    {"parchment", "radius 8", 0x2d118d23d97534c7ULL},
    {"parchment", "radius 12", 0x295ce6595582cf25ULL},
    {"parchment", "radius 16", 0x76837af3e7385df5ULL},
    {"parchment", "background image", 0xd0f9d63e39aca09bULL},
    {"parchment", "own colours", 0xbe7f67f254b850b7ULL},
};

uint64_t measure(const std::string& theme, const std::string& what) {
  const char* id = theme.c_str();
  if (what == "background image") return sweep(with_background(id));
  if (what == "own colours") return sweep(with_own_colours(id));
  return sweep(with_radius(id, std::atoi(what.substr(what.find(' ') + 1).c_str())));
}

}  // namespace

int main() {
  if (std::getenv("THEME_PIN_DUMP") != nullptr) {
    for (const char* theme : kThemes) {
      for (const char* what : {"radius 0", "radius 4", "radius 8", "radius 12", "radius 16",
                               "background image", "own colours"}) {
        std::printf("    {\"%s\", \"%s\", 0x%016llxULL},\n", theme, what,
                    static_cast<unsigned long long>(measure(theme, what)));
      }
    }
    return 0;
  }
  check(std::size(kPins) == 21, "three themes, seven option sets each");
  for (const auto& pin : kPins) {
    check(measure(pin.theme, pin.what) == pin.hash,
          std::string("the stylesheet is unchanged: ") + pin.theme + ", " + pin.what);
  }
  // The pins are worth nothing if the options they vary never reach the sheet.
  for (const char* theme : kThemes) {
    ThemeOptions stock;
    stock.theme_id = theme;
    const uint64_t plain = sweep(stock);
    for (const char* what : {"radius 0", "radius 16", "background image", "own colours"}) {
      check(measure(theme, what) != plain, std::string(theme) + ": " + what + " changes the sheet");
    }
  }
  std::cout << "theme_stylesheet_pin_tests: " << (g_checks - g_failures) << "/" << g_checks << " passed\n";
  return g_failures == 0 ? 0 : 1;
}
