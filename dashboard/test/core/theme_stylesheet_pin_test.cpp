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

// One sheet each. Last recorded for the text roles, key caps and the command palette's query.
const Stock kStock[] = {
    {"obsidian", 0, "", 1.0, 0xd4cc1b72a88d2ee0ULL},
    {"obsidian", 0, "", 1.2, 0x6817d84180d1cccaULL},
    {"obsidian", 0, "#10b981", 1.0, 0x851631dbf4c0e5f9ULL},
    {"obsidian", 0, "#10b981", 1.2, 0x2e8cc17db234b633ULL},
    {"obsidian", 0, "#123456", 1.0, 0xd619c044420776f2ULL},
    {"obsidian", 0, "#123456", 1.2, 0xcbe2dff9469c0d18ULL},
    {"obsidian", 1, "", 1.0, 0x43f510ecfb1cd4efULL},
    {"obsidian", 1, "", 1.2, 0x904fea6863fde36fULL},
    {"obsidian", 1, "#10b981", 1.0, 0x763fafb174fd2034ULL},
    {"obsidian", 1, "#10b981", 1.2, 0x058ade8647007cd0ULL},
    {"obsidian", 1, "#123456", 1.0, 0x892c1b2b065e9cc3ULL},
    {"obsidian", 1, "#123456", 1.2, 0x63d462386efa2c67ULL},
    {"obsidian", 2, "", 1.0, 0xb359b1b4e74fcf97ULL},
    {"obsidian", 2, "", 1.2, 0x7870bdf8c609bf17ULL},
    {"obsidian", 2, "#10b981", 1.0, 0xd6fff2df86cb0580ULL},
    {"obsidian", 2, "#10b981", 1.2, 0xfc8c273256d0824cULL},
    {"obsidian", 2, "#123456", 1.0, 0x6852dd7b3e2a7083ULL},
    {"obsidian", 2, "#123456", 1.2, 0x9fb78daf218a8c3bULL},
    {"velvet", 0, "", 1.0, 0xd09ac8d8e70a8c16ULL},
    {"velvet", 0, "", 1.2, 0x9d6cd66561c56f64ULL},
    {"velvet", 0, "#10b981", 1.0, 0xec09bf8f9a14f0a0ULL},
    {"velvet", 0, "#10b981", 1.2, 0x97120ba1bff0be72ULL},
    {"velvet", 0, "#123456", 1.0, 0xcffdbfab99cac9beULL},
    {"velvet", 0, "#123456", 1.2, 0x1be1d2e3d5a75e78ULL},
    {"velvet", 1, "", 1.0, 0x91b9b9d68e52ce91ULL},
    {"velvet", 1, "", 1.2, 0x5d585c2de6f8bda5ULL},
    {"velvet", 1, "#10b981", 1.0, 0xf81b4195b3ff8c8bULL},
    {"velvet", 1, "#10b981", 1.2, 0x0c3ef41023510d3fULL},
    {"velvet", 1, "#123456", 1.0, 0xd0a2751a1af4be8bULL},
    {"velvet", 1, "#123456", 1.2, 0x386d21cc1a18cf93ULL},
    {"velvet", 2, "", 1.0, 0xebbf8c6f7fad7127ULL},
    {"velvet", 2, "", 1.2, 0x3dfaf46f3633d4b7ULL},
    {"velvet", 2, "#10b981", 1.0, 0xaabc89aa2c72e07bULL},
    {"velvet", 2, "#10b981", 1.2, 0x103cdb6f24f384ebULL},
    {"velvet", 2, "#123456", 1.0, 0x95c129a3925658afULL},
    {"velvet", 2, "#123456", 1.2, 0x642f0ad90f47af57ULL},
    {"parchment", 0, "", 1.0, 0x2f7d6b58f3209da8ULL},
    {"parchment", 0, "", 1.2, 0x6eca6b542fbba0a6ULL},
    {"parchment", 0, "#10b981", 1.0, 0x775f26ed37126bdaULL},
    {"parchment", 0, "#10b981", 1.2, 0xdc6408845e9a8318ULL},
    {"parchment", 0, "#123456", 1.0, 0xa438d8cb05687808ULL},
    {"parchment", 0, "#123456", 1.2, 0x014ba07b150badb6ULL},
    {"parchment", 1, "", 1.0, 0x29f922a72c174363ULL},
    {"parchment", 1, "", 1.2, 0x94a6d2c99571cddfULL},
    {"parchment", 1, "#10b981", 1.0, 0xbcbb763339d116fdULL},
    {"parchment", 1, "#10b981", 1.2, 0x702699a775cd991dULL},
    {"parchment", 1, "#123456", 1.0, 0x9f9a6e03ef165d2dULL},
    {"parchment", 1, "#123456", 1.2, 0x8d8075f02d46f2f1ULL},
    {"parchment", 2, "", 1.0, 0x2c1969ecbb654397ULL},
    {"parchment", 2, "", 1.2, 0x8122c8132a55bd4bULL},
    {"parchment", 2, "#10b981", 1.0, 0x09b5d8ef34aace9dULL},
    {"parchment", 2, "#10b981", 1.2, 0x568be74872b48ca5ULL},
    {"parchment", 2, "#123456", 1.0, 0x5f32996b08f7d2f7ULL},
    {"parchment", 2, "#123456", 1.2, 0xd5914e4affe6e813ULL},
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
    {"obsidian", "radius 0", 0x96052bcc2e1beec8ULL},
    {"obsidian", "radius 4", 0x1918be0059b4e310ULL},
    {"obsidian", "radius 8", 0xef6792350b3e2a20ULL},
    {"obsidian", "radius 12", 0x7a9ce57f528281e2ULL},
    {"obsidian", "radius 16", 0x8f8692ff46f5a6c4ULL},
    {"obsidian", "background image", 0xd84294765622f6ceULL},
    {"obsidian", "own colours", 0xa071a5fe4d254f00ULL},
    {"velvet", "radius 0", 0x1adca345b10cee62ULL},
    {"velvet", "radius 4", 0x6b593e7752cf51b6ULL},
    {"velvet", "radius 8", 0x6f89d1ba8eeb4c3eULL},
    {"velvet", "radius 12", 0x1bc1263d80fb58e0ULL},
    {"velvet", "radius 16", 0x9b8435b5aef0ec06ULL},
    {"velvet", "background image", 0x152e41c4a09c18bcULL},
    {"velvet", "own colours", 0xd8db3fc05f2cab3eULL},
    {"parchment", "radius 0", 0x9bcb60b6c599d890ULL},
    {"parchment", "radius 4", 0x2c0f756b2cae4e68ULL},
    {"parchment", "radius 8", 0xdfadd585cc062b58ULL},
    {"parchment", "radius 12", 0x72714d126fc136aeULL},
    {"parchment", "radius 16", 0x6ff32349d88bd33cULL},
    {"parchment", "background image", 0xd0dd854a020aeb68ULL},
    {"parchment", "own colours", 0x9e42fb62d0dcd41eULL},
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
