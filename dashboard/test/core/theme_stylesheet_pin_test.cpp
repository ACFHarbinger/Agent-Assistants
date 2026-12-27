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

// One sheet each. Last recorded when the job list got its panel (two rules for jobListPanel
// and jobListRow): every row changed, as it does when a rule is added.
const Stock kStock[] = {
    {"obsidian", 0, "", 1.0, 0x0b51b72e6499092bULL},
    {"obsidian", 0, "", 1.2, 0x3c88bbd96c8f412bULL},
    {"obsidian", 0, "#10b981", 1.0, 0x8c20837d1a24a004ULL},
    {"obsidian", 0, "#10b981", 1.2, 0x36a6fda17fcc8ad0ULL},
    {"obsidian", 0, "#123456", 1.0, 0xed6d1c200f7e81b3ULL},
    {"obsidian", 0, "#123456", 1.2, 0xcd71d059ee2a22a3ULL},
    {"obsidian", 1, "", 1.0, 0x934f099cbe0e0c08ULL},
    {"obsidian", 1, "", 1.2, 0x957e5c87dc205614ULL},
    {"obsidian", 1, "#10b981", 1.0, 0x102f1a7d06781cedULL},
    {"obsidian", 1, "#10b981", 1.2, 0xa37f4fc33ad773b1ULL},
    {"obsidian", 1, "#123456", 1.0, 0x628b0e081df71548ULL},
    {"obsidian", 1, "#123456", 1.2, 0xb9bb1020e7763304ULL},
    {"obsidian", 2, "", 1.0, 0xe783d64a87ba7c20ULL},
    {"obsidian", 2, "", 1.2, 0xecc7e30491d55736ULL},
    {"obsidian", 2, "#10b981", 1.0, 0xd9b6e733d295f799ULL},
    {"obsidian", 2, "#10b981", 1.2, 0xf3c93cb095019d93ULL},
    {"obsidian", 2, "#123456", 1.0, 0x9b6825510f0efc1cULL},
    {"obsidian", 2, "#123456", 1.2, 0x3987ca157292598aULL},
    {"velvet", 0, "", 1.0, 0x784805533f031a07ULL},
    {"velvet", 0, "", 1.2, 0x22663c757fbe9657ULL},
    {"velvet", 0, "#10b981", 1.0, 0x3781af7b29b48fe2ULL},
    {"velvet", 0, "#10b981", 1.2, 0x723a50d511a0115eULL},
    {"velvet", 0, "#123456", 1.0, 0xa2bc6ba3762f286eULL},
    {"velvet", 0, "#123456", 1.2, 0x29dcb4194e0aa856ULL},
    {"velvet", 1, "", 1.0, 0x96b7c66a0222eaa6ULL},
    {"velvet", 1, "", 1.2, 0x9df1e2a68ddd1ac2ULL},
    {"velvet", 1, "#10b981", 1.0, 0xdb18ad5fd3c01cd9ULL},
    {"velvet", 1, "#10b981", 1.2, 0x8426f4cf0e976911ULL},
    {"velvet", 1, "#123456", 1.0, 0x3b702601147e021bULL},
    {"velvet", 1, "#123456", 1.2, 0xcfee33552a06959bULL},
    {"velvet", 2, "", 1.0, 0x1078c4601b35c396ULL},
    {"velvet", 2, "", 1.2, 0x333adcea60ce494cULL},
    {"velvet", 2, "#10b981", 1.0, 0x1059686df4259ae7ULL},
    {"velvet", 2, "#10b981", 1.2, 0xfec640684d0c585dULL},
    {"velvet", 2, "#123456", 1.0, 0x47e5741133dfc119ULL},
    {"velvet", 2, "#123456", 1.2, 0xd7acd54a78c6ccffULL},
    {"parchment", 0, "", 1.0, 0x97dad82fe22b23e8ULL},
    {"parchment", 0, "", 1.2, 0xd6e45370c5d0b2ccULL},
    {"parchment", 0, "#10b981", 1.0, 0x71e12389c6156dc2ULL},
    {"parchment", 0, "#10b981", 1.2, 0x27407757374e3b86ULL},
    {"parchment", 0, "#123456", 1.0, 0xf5ef4f0f4088a919ULL},
    {"parchment", 0, "#123456", 1.2, 0xdaf5aed7dee42c59ULL},
    {"parchment", 1, "", 1.0, 0xff027953d73a4251ULL},
    {"parchment", 1, "", 1.2, 0x00d7d7d3626c2a95ULL},
    {"parchment", 1, "#10b981", 1.0, 0x03c08f0d86046839ULL},
    {"parchment", 1, "#10b981", 1.2, 0xaf1c998e46aaef25ULL},
    {"parchment", 1, "#123456", 1.0, 0x80310c55811ae556ULL},
    {"parchment", 1, "#123456", 1.2, 0xee7cd622e5a61bf6ULL},
    {"parchment", 2, "", 1.0, 0x7cf3f1b9ad907897ULL},
    {"parchment", 2, "", 1.2, 0x49e2cfb0bc94dc7dULL},
    {"parchment", 2, "#10b981", 1.0, 0x9b411bee84e94103ULL},
    {"parchment", 2, "#10b981", 1.2, 0xfcb1a2cbe2ccceb1ULL},
    {"parchment", 2, "#123456", 1.0, 0x3bc50de0745cbbbeULL},
    {"parchment", 2, "#123456", 1.2, 0xc6cf73423b603cfcULL},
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
    {"obsidian", "radius 0", 0x1d1af04209b535d9ULL},
    {"obsidian", "radius 4", 0xebcedc6bd73d4015ULL},
    {"obsidian", "radius 8", 0x3d163f3685404dddULL},
    {"obsidian", "radius 12", 0x0e314642fd677f81ULL},
    {"obsidian", "radius 16", 0x78e91353f913ed79ULL},
    {"obsidian", "background image", 0x38bb3480da671f77ULL},
    {"obsidian", "own colours", 0x53b4348bc8cb71edULL},
    {"velvet", "radius 0", 0xa194aa05ae0bf621ULL},
    {"velvet", "radius 4", 0xa67562408d94ad5dULL},
    {"velvet", "radius 8", 0x4841e87d024bef4dULL},
    {"velvet", "radius 12", 0xfac0f87cbdc6a4adULL},
    {"velvet", "radius 16", 0x05c1132e8cabe3f9ULL},
    {"velvet", "background image", 0xbb602c281b61da9bULL},
    {"velvet", "own colours", 0x96966aa501ecc489ULL},
    {"parchment", "radius 0", 0x708b060bc068362fULL},
    {"parchment", "radius 4", 0xc5a386b54a84ba1bULL},
    {"parchment", "radius 8", 0x8d1e1186f933e1bbULL},
    {"parchment", "radius 12", 0x5794be322d5d3c73ULL},
    {"parchment", "radius 16", 0xabb53d43f527bbbbULL},
    {"parchment", "background image", 0x5a0d1a7e16d097efULL},
    {"parchment", "own colours", 0x1c1e5874863c87ebULL},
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
