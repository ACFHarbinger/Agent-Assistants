// The application stylesheet, byte for byte. Two tables: the stock themes at every density,
// with and without an accent, at two text scales; and the options a person may choose beyond
// those (a corner radius, the ends of the text scale, a background image, colours of one's
// own). The font family is set on the application, not in the sheet. A change that is meant
// to move no pixel (a split of a source file, sizes read from one table) must leave every row
// alone; a change that is meant to be seen is made here too, by printing both tables again:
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

struct Stock {
  const char* theme;
  int density;
  const char* accent;
  double scale;
  uint64_t hash;
};

// One sheet each. Last recorded when layout gaps began to follow the density: the Compact and
// Spacious rows changed, no Comfortable one did.
const Stock kStock[] = {
    {"obsidian", 0, "", 1.0, 0x0984d1cd3262ae12ULL},
    {"obsidian", 0, "", 1.2, 0xad5f6debf37db288ULL},
    {"obsidian", 0, "#10b981", 1.0, 0x406c220f4c570555ULL},
    {"obsidian", 0, "#10b981", 1.2, 0x94f950e49584d92bULL},
    {"obsidian", 0, "#123456", 1.0, 0x9c76e1cb446ed244ULL},
    {"obsidian", 0, "#123456", 1.2, 0xa31e60677cd68d46ULL},
    {"obsidian", 1, "", 1.0, 0x43f510ecfb1cd4efULL},
    {"obsidian", 1, "", 1.2, 0x904fea6863fde36fULL},
    {"obsidian", 1, "#10b981", 1.0, 0x763fafb174fd2034ULL},
    {"obsidian", 1, "#10b981", 1.2, 0x058ade8647007cd0ULL},
    {"obsidian", 1, "#123456", 1.0, 0x892c1b2b065e9cc3ULL},
    {"obsidian", 1, "#123456", 1.2, 0x63d462386efa2c67ULL},
    {"obsidian", 2, "", 1.0, 0xf1796c9506649ad3ULL},
    {"obsidian", 2, "", 1.2, 0x7a07c82abcb87fd9ULL},
    {"obsidian", 2, "#10b981", 1.0, 0x4ec4b01666d622b0ULL},
    {"obsidian", 2, "#10b981", 1.2, 0xe65d41f57ec137d6ULL},
    {"obsidian", 2, "#123456", 1.0, 0x15bff526a929259fULL},
    {"obsidian", 2, "#123456", 1.2, 0xb6576a2fdb28becdULL},
    {"velvet", 0, "", 1.0, 0xfb214977278c3318ULL},
    {"velvet", 0, "", 1.2, 0x7118273754aaafc2ULL},
    {"velvet", 0, "#10b981", 1.0, 0xf4feb90bea852d52ULL},
    {"velvet", 0, "#10b981", 1.2, 0xef488ed8ccd8c390ULL},
    {"velvet", 0, "#123456", 1.0, 0xcf5365ce33e3aac0ULL},
    {"velvet", 0, "#123456", 1.2, 0xc3ffbe57f31543a6ULL},
    {"velvet", 1, "", 1.0, 0x91b9b9d68e52ce91ULL},
    {"velvet", 1, "", 1.2, 0x5d585c2de6f8bda5ULL},
    {"velvet", 1, "#10b981", 1.0, 0xf81b4195b3ff8c8bULL},
    {"velvet", 1, "#10b981", 1.2, 0x0c3ef41023510d3fULL},
    {"velvet", 1, "#123456", 1.0, 0xd0a2751a1af4be8bULL},
    {"velvet", 1, "#123456", 1.2, 0x386d21cc1a18cf93ULL},
    {"velvet", 2, "", 1.0, 0xd0533f2294006fe3ULL},
    {"velvet", 2, "", 1.2, 0x9534f5ebfa324df9ULL},
    {"velvet", 2, "#10b981", 1.0, 0x0b199e69aae57897ULL},
    {"velvet", 2, "#10b981", 1.2, 0x13d499c9fc5fbebdULL},
    {"velvet", 2, "#123456", 1.0, 0xacffdd123a79542bULL},
    {"velvet", 2, "#123456", 1.2, 0xdfcbc8d516bf1219ULL},
    {"parchment", 0, "", 1.0, 0xe53f0a559533353aULL},
    {"parchment", 0, "", 1.2, 0x40d07174f0a8e194ULL},
    {"parchment", 0, "#10b981", 1.0, 0x9546aa8f40783facULL},
    {"parchment", 0, "#10b981", 1.2, 0x992feb6282c73f46ULL},
    {"parchment", 0, "#123456", 1.0, 0xb7d3642a09d2471aULL},
    {"parchment", 0, "#123456", 1.2, 0x67f050b35902e6a4ULL},
    {"parchment", 1, "", 1.0, 0x29f922a72c174363ULL},
    {"parchment", 1, "", 1.2, 0x94a6d2c99571cddfULL},
    {"parchment", 1, "#10b981", 1.0, 0xbcbb763339d116fdULL},
    {"parchment", 1, "#10b981", 1.2, 0x702699a775cd991dULL},
    {"parchment", 1, "#123456", 1.0, 0x9f9a6e03ef165d2dULL},
    {"parchment", 1, "#123456", 1.2, 0x8d8075f02d46f2f1ULL},
    {"parchment", 2, "", 1.0, 0xa12f16bfebb02ed3ULL},
    {"parchment", 2, "", 1.2, 0x651ccf34be229e1dULL},
    {"parchment", 2, "#10b981", 1.0, 0x5b1dd2a7d621a2edULL},
    {"parchment", 2, "#10b981", 1.2, 0xf89d19429cddefb3ULL},
    {"parchment", 2, "#123456", 1.0, 0x5746eb955f46aa33ULL},
    {"parchment", 2, "#123456", 1.2, 0x4d8093fcd8fa1745ULL},
};

ThemeOptions stock_options(const Stock& row) {
  ThemeOptions o;
  o.theme_id = row.theme;
  o.density = static_cast<UiDensity>(row.density);
  o.accent_override = row.accent;
  o.font_scale = row.scale;
  return o;
}

struct Pin {
  const char* theme;
  const char* what;
  uint64_t hash;
};

// Each row is sweep(): every density at four text scales. Last recorded with the stock table.
const Pin kPins[] = {
    {"obsidian", "radius 0", 0xd142e6b05b373a8eULL},
    {"obsidian", "radius 4", 0xcd86fdfd3d6265aeULL},
    {"obsidian", "radius 8", 0x0a6eea0d81fc5bdeULL},
    {"obsidian", "radius 12", 0x4e91f31c95c914a4ULL},
    {"obsidian", "radius 16", 0xeb0023e38bcb2f76ULL},
    {"obsidian", "background image", 0x7b5d3ff4190ddb54ULL},
    {"obsidian", "own colours", 0xcd593cb4d635f00eULL},
    {"velvet", "radius 0", 0x93300eb3bf8d82a4ULL},
    {"velvet", "radius 4", 0xe4f79f03e06e90b0ULL},
    {"velvet", "radius 8", 0x3e02c78d20ae21d8ULL},
    {"velvet", "radius 12", 0x0a7ac0d5258668b6ULL},
    {"velvet", "radius 16", 0x0ca96fefb8982854ULL},
    {"velvet", "background image", 0xd3a52f5d60a837deULL},
    {"velvet", "own colours", 0x5d236ab7d4f89190ULL},
    {"parchment", "radius 0", 0x3cf45fe086356132ULL},
    {"parchment", "radius 4", 0x4e4069f0c4200f72ULL},
    {"parchment", "radius 8", 0x2a05aefa90634f72ULL},
    {"parchment", "radius 12", 0x6e924a3c1ac33494ULL},
    {"parchment", "radius 16", 0x30d98a5683b75f3aULL},
    {"parchment", "background image", 0xbd3d52f410a36bdeULL},
    {"parchment", "own colours", 0x2a1854123befa970ULL},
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
    std::printf("const Stock kStock[] = {\n");
    for (const char* theme : kThemes) {
      for (int density = 0; density < 3; ++density) {
        for (const char* accent : {"", "#10b981", "#123456"}) {
          for (const double scale : {1.0, 1.2}) {
            const Stock row{theme, density, accent, scale, 0};
            std::printf("    {\"%s\", %d, \"%s\", %.1f, 0x%016llxULL},\n", theme, density, accent, scale,
                        static_cast<unsigned long long>(fnv1a(stylesheet_for_theme(stock_options(row)))));
          }
        }
      }
    }
    std::printf("};\n\nconst Pin kPins[] = {\n");
    for (const char* theme : kThemes) {
      for (const char* what : {"radius 0", "radius 4", "radius 8", "radius 12", "radius 16",
                               "background image", "own colours"}) {
        std::printf("    {\"%s\", \"%s\", 0x%016llxULL},\n", theme, what,
                    static_cast<unsigned long long>(measure(theme, what)));
      }
    }
    std::printf("};\n");
    return 0;
  }
  check(std::size(kStock) == 54, "three themes, three densities, three accents, two text scales");
  for (const auto& row : kStock) {
    ThemeOptions o = stock_options(row);
    const std::string what = std::string(row.theme) + ", density " + std::to_string(row.density) + ", accent '" +
                             row.accent + "', scale " + std::to_string(row.scale);
    check(fnv1a(stylesheet_for_theme(o)) == row.hash, "the stock stylesheet is unchanged: " + what);
    // A background that is on but has no image, and empty overrides, change nothing.
    o.background.enabled = true;
    o.colors[row.theme]["text"] = "";
    check(fnv1a(stylesheet_for_theme(o)) == row.hash, "nor by an empty background or override: " + what);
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
