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

// One sheet each. Last recorded when the sidebar's desk list got its line (two rules for
// navDeskRule): every row changed, as it does when a rule is added.
const Stock kStock[] = {
    {"obsidian", 0, "", 1.0, 0x505153fbbc074533ULL},
    {"obsidian", 0, "", 1.2, 0x9a51060c8bf40389ULL},
    {"obsidian", 0, "#10b981", 1.0, 0x7bb955f7ec59bd2cULL},
    {"obsidian", 0, "#10b981", 1.2, 0xbf46abbaa713f6d2ULL},
    {"obsidian", 0, "#123456", 1.0, 0xc844534c3c5a27e5ULL},
    {"obsidian", 0, "#123456", 1.2, 0xae405b6b5721db3fULL},
    {"obsidian", 1, "", 1.0, 0x6c5dce6af2a38ee8ULL},
    {"obsidian", 1, "", 1.2, 0xa1917ca1be942430ULL},
    {"obsidian", 1, "#10b981", 1.0, 0x023b9537ae670b83ULL},
    {"obsidian", 1, "#10b981", 1.2, 0x613768e8880b8dbfULL},
    {"obsidian", 1, "#123456", 1.0, 0x7122759c5d69ec3cULL},
    {"obsidian", 1, "#123456", 1.2, 0x58276af185056750ULL},
    {"obsidian", 2, "", 1.0, 0xa4c16552a948fdecULL},
    {"obsidian", 2, "", 1.2, 0x500095bafef91f26ULL},
    {"obsidian", 2, "#10b981", 1.0, 0xe2cddaef79bed30fULL},
    {"obsidian", 2, "#10b981", 1.2, 0xf46e619e99c32e69ULL},
    {"obsidian", 2, "#123456", 1.0, 0x42974355d781e888ULL},
    {"obsidian", 2, "#123456", 1.2, 0xa52b7b4a954315baULL},
    {"velvet", 0, "", 1.0, 0x09c90cad5a77bafeULL},
    {"velvet", 0, "", 1.2, 0x33427410e21f27b4ULL},
    {"velvet", 0, "#10b981", 1.0, 0x4523a197dece9424ULL},
    {"velvet", 0, "#10b981", 1.2, 0x6f08393389b38446ULL},
    {"velvet", 0, "#123456", 1.0, 0x85f938fb48e67626ULL},
    {"velvet", 0, "#123456", 1.2, 0x76184fb3efef9718ULL},
    {"velvet", 1, "", 1.0, 0xad418ca8d02e6393ULL},
    {"velvet", 1, "", 1.2, 0x0b43daaf6ab1470bULL},
    {"velvet", 1, "#10b981", 1.0, 0x167b1441c5683e01ULL},
    {"velvet", 1, "#10b981", 1.2, 0x26c666bb0eb6d889ULL},
    {"velvet", 1, "#123456", 1.0, 0x2602fa4ef064960dULL},
    {"velvet", 1, "#123456", 1.2, 0x42ad9134aef7f619ULL},
    {"velvet", 2, "", 1.0, 0xa97aba439f4883fdULL},
    {"velvet", 2, "", 1.2, 0x6a7813f150827167ULL},
    {"velvet", 2, "#10b981", 1.0, 0xd060600549e9b89dULL},
    {"velvet", 2, "#10b981", 1.2, 0xdac008e4e9f84eefULL},
    {"velvet", 2, "#123456", 1.0, 0xcc33d63c4245c255ULL},
    {"velvet", 2, "#123456", 1.2, 0xc8b44353895e1457ULL},
    {"parchment", 0, "", 1.0, 0x95a6bf61caa91c46ULL},
    {"parchment", 0, "", 1.2, 0xd1419f13e0812938ULL},
    {"parchment", 0, "#10b981", 1.0, 0x3e6717342c5c5228ULL},
    {"parchment", 0, "#10b981", 1.2, 0x8c304f030a84afdaULL},
    {"parchment", 0, "#123456", 1.0, 0xaa666ad5be5e44a6ULL},
    {"parchment", 0, "#123456", 1.2, 0x2c120a2931cc9140ULL},
    {"parchment", 1, "", 1.0, 0x8b588aec0d460377ULL},
    {"parchment", 1, "", 1.2, 0xa3ce429a15021533ULL},
    {"parchment", 1, "#10b981", 1.0, 0x4e8634267a531d01ULL},
    {"parchment", 1, "#10b981", 1.2, 0xbfc9e5b9dba13601ULL},
    {"parchment", 1, "#123456", 1.0, 0xfa07455882ddbd41ULL},
    {"parchment", 1, "#123456", 1.2, 0xb902c8dee1f85ecdULL},
    {"parchment", 2, "", 1.0, 0x27167bc652cca8a7ULL},
    {"parchment", 2, "", 1.2, 0xe0324d45d60d4149ULL},
    {"parchment", 2, "#10b981", 1.0, 0x0097156ab2a2c1a9ULL},
    {"parchment", 2, "#10b981", 1.2, 0x7c827cf96f061907ULL},
    {"parchment", 2, "#123456", 1.0, 0xd2e4db269d2349efULL},
    {"parchment", 2, "#123456", 1.2, 0x456f6544e5116099ULL},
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
    {"obsidian", "radius 0", 0x3a2bd1a8a993417eULL},
    {"obsidian", "radius 4", 0x9dcf9b42a8a4b186ULL},
    {"obsidian", "radius 8", 0xe729c56e23ccf9eeULL},
    {"obsidian", "radius 12", 0x8deb20efde560570ULL},
    {"obsidian", "radius 16", 0x9d62a33569c630e2ULL},
    {"obsidian", "background image", 0xd509a6012707904cULL},
    {"obsidian", "own colours", 0x17d05dfef74c2eeeULL},
    {"velvet", "radius 0", 0xfa6b1d1a1591ff2cULL},
    {"velvet", "radius 4", 0xfed6424f9236d288ULL},
    {"velvet", "radius 8", 0xec39f8ee9910c748ULL},
    {"velvet", "radius 12", 0x63e0778ac0b347d6ULL},
    {"velvet", "radius 16", 0xcd0cb1c74dcea5b4ULL},
    {"velvet", "background image", 0xfd41487c1a06784eULL},
    {"velvet", "own colours", 0xbd838c62463855b0ULL},
    {"parchment", "radius 0", 0x039cf6556f677722ULL},
    {"parchment", "radius 4", 0x4636fed13565b992ULL},
    {"parchment", "radius 8", 0x8c71ca8f11f610e2ULL},
    {"parchment", "radius 12", 0xfc78d500fb532ae4ULL},
    {"parchment", "radius 16", 0x811150664ee4457aULL},
    {"parchment", "background image", 0x1d7f3d1adf0c5716ULL},
    {"parchment", "own colours", 0x51eb936dcb63ced0ULL},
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
