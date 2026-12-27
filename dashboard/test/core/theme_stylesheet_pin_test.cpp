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

// One sheet each. Last recorded when Compact and Spacious moved further from Comfortable: the
// rows of those two densities changed and no row of Comfortable (density 1) did.
const Stock kStock[] = {
    {"obsidian", 0, "", 1.0, 0xa2b60adf866400abULL},
    {"obsidian", 0, "", 1.2, 0x45f0827fcdfe8be7ULL},
    {"obsidian", 0, "#10b981", 1.0, 0xc0b9f62a7221f684ULL},
    {"obsidian", 0, "#10b981", 1.2, 0xfac1f4b352b9c7b4ULL},
    {"obsidian", 0, "#123456", 1.0, 0x38d914cd6ef2e883ULL},
    {"obsidian", 0, "#123456", 1.2, 0xd72d9c026d7cc2bfULL},
    {"obsidian", 1, "", 1.0, 0x934f099cbe0e0c08ULL},
    {"obsidian", 1, "", 1.2, 0x957e5c87dc205614ULL},
    {"obsidian", 1, "#10b981", 1.0, 0x102f1a7d06781cedULL},
    {"obsidian", 1, "#10b981", 1.2, 0xa37f4fc33ad773b1ULL},
    {"obsidian", 1, "#123456", 1.0, 0x628b0e081df71548ULL},
    {"obsidian", 1, "#123456", 1.2, 0xb9bb1020e7763304ULL},
    {"obsidian", 2, "", 1.0, 0x44743d6ab63d8d8eULL},
    {"obsidian", 2, "", 1.2, 0x81f2a7d834280480ULL},
    {"obsidian", 2, "#10b981", 1.0, 0xd23f44d987785937ULL},
    {"obsidian", 2, "#10b981", 1.2, 0xd7f1ec0f98b6688dULL},
    {"obsidian", 2, "#123456", 1.0, 0xca93c05ff8586666ULL},
    {"obsidian", 2, "#123456", 1.2, 0xcd3b38914817d248ULL},
    {"velvet", 0, "", 1.0, 0x800d744f123e894fULL},
    {"velvet", 0, "", 1.2, 0x1eeb83d7f27e09fbULL},
    {"velvet", 0, "#10b981", 1.0, 0x99e1b01ba37450baULL},
    {"velvet", 0, "#10b981", 1.2, 0x7811f18660174542ULL},
    {"velvet", 0, "#123456", 1.0, 0xdf8cd2c124cd1d86ULL},
    {"velvet", 0, "#123456", 1.2, 0xe7a57892d75ef402ULL},
    {"velvet", 1, "", 1.0, 0x96b7c66a0222eaa6ULL},
    {"velvet", 1, "", 1.2, 0x9df1e2a68ddd1ac2ULL},
    {"velvet", 1, "#10b981", 1.0, 0xdb18ad5fd3c01cd9ULL},
    {"velvet", 1, "#10b981", 1.2, 0x8426f4cf0e976911ULL},
    {"velvet", 1, "#123456", 1.0, 0x3b702601147e021bULL},
    {"velvet", 1, "#123456", 1.2, 0xcfee33552a06959bULL},
    {"velvet", 2, "", 1.0, 0x8f3900c5e5fdbb50ULL},
    {"velvet", 2, "", 1.2, 0x242e6ae4e1a79ce2ULL},
    {"velvet", 2, "#10b981", 1.0, 0x8c3fc10484ffe515ULL},
    {"velvet", 2, "#10b981", 1.2, 0xff3cf3a3d54be877ULL},
    {"velvet", 2, "#123456", 1.0, 0xe7a62472990e3c0fULL},
    {"velvet", 2, "#123456", 1.2, 0xe62a476ceb863559ULL},
    {"parchment", 0, "", 1.0, 0x4e219b75ecdc4e90ULL},
    {"parchment", 0, "", 1.2, 0x03a0b453e4e56ae0ULL},
    {"parchment", 0, "#10b981", 1.0, 0x39e5947914a092eaULL},
    {"parchment", 0, "#10b981", 1.2, 0x4606b05ae481939aULL},
    {"parchment", 0, "#123456", 1.0, 0x160448aca9959779ULL},
    {"parchment", 0, "#123456", 1.2, 0x80c5782404eba8edULL},
    {"parchment", 1, "", 1.0, 0xff027953d73a4251ULL},
    {"parchment", 1, "", 1.2, 0x00d7d7d3626c2a95ULL},
    {"parchment", 1, "#10b981", 1.0, 0x03c08f0d86046839ULL},
    {"parchment", 1, "#10b981", 1.2, 0xaf1c998e46aaef25ULL},
    {"parchment", 1, "#123456", 1.0, 0x80310c55811ae556ULL},
    {"parchment", 1, "#123456", 1.2, 0xee7cd622e5a61bf6ULL},
    {"parchment", 2, "", 1.0, 0x86782cd9b9cf1e89ULL},
    {"parchment", 2, "", 1.2, 0x88c6c95bec1d08bbULL},
    {"parchment", 2, "#10b981", 1.0, 0x310c9a5b14e71da5ULL},
    {"parchment", 2, "#10b981", 1.2, 0xa8f8af106e84df2fULL},
    {"parchment", 2, "#123456", 1.0, 0x5931cfbd66ff1ed8ULL},
    {"parchment", 2, "#123456", 1.2, 0xf19dfa88523479f2ULL},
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
    {"obsidian", "radius 0", 0xcc4ed952ae98daefULL},
    {"obsidian", "radius 4", 0xa54ace9c9c02b057ULL},
    {"obsidian", "radius 8", 0xab25790de4bb382fULL},
    {"obsidian", "radius 12", 0x9c5e21c66f1fa05bULL},
    {"obsidian", "radius 16", 0x3fb1299577be992bULL},
    {"obsidian", "background image", 0x377c480f90566295ULL},
    {"obsidian", "own colours", 0x87aab79886444e37ULL},
    {"velvet", "radius 0", 0x46e016f7d4d38d73ULL},
    {"velvet", "radius 4", 0xe6f82437f85c0ec3ULL},
    {"velvet", "radius 8", 0x30e9acca6e3ec35bULL},
    {"velvet", "radius 12", 0x61ac96ea9efb115bULL},
    {"velvet", "radius 16", 0xcf2fb93e0efb921fULL},
    {"velvet", "background image", 0x5819233aaf4b703dULL},
    {"velvet", "own colours", 0xffb8d92a4c59d303ULL},
    {"parchment", "radius 0", 0x2abf154e3dae7a95ULL},
    {"parchment", "radius 4", 0x3a4245ed46266bf5ULL},
    {"parchment", "radius 8", 0xca79d073497e28edULL},
    {"parchment", "radius 12", 0x21d165dfd40cb06dULL},
    {"parchment", "radius 16", 0x8052022ed9379f45ULL},
    {"parchment", "background image", 0xcf898b5aecac63bdULL},
    {"parchment", "own colours", 0x6d15601fcb373e85ULL},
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
