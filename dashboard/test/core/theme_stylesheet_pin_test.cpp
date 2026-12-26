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
    {"obsidian", 0, "", 1.0, 0x0eab633571171a7dULL},
    {"obsidian", 0, "", 1.2, 0x7781ad227f07d35fULL},
    {"obsidian", 0, "#10b981", 1.0, 0xf562cf97892b7696ULL},
    {"obsidian", 0, "#10b981", 1.2, 0xfe5390a9caeaeaa0ULL},
    {"obsidian", 0, "#123456", 1.0, 0xc8df73991183dee3ULL},
    {"obsidian", 0, "#123456", 1.2, 0xfa2d818e6624cd91ULL},
    {"obsidian", 1, "", 1.0, 0x2c45279c4922fa9cULL},
    {"obsidian", 1, "", 1.2, 0x872d3cefb411da4cULL},
    {"obsidian", 1, "#10b981", 1.0, 0x7f1475d81804aeefULL},
    {"obsidian", 1, "#10b981", 1.2, 0x751b30fb3fa0d14bULL},
    {"obsidian", 1, "#123456", 1.0, 0x5c8a01f0889e9d18ULL},
    {"obsidian", 1, "#123456", 1.2, 0xaf4a5577f8ec2decULL},
    {"obsidian", 2, "", 1.0, 0x55ef5cdcefa6a420ULL},
    {"obsidian", 2, "", 1.2, 0x137f4c82f63f89baULL},
    {"obsidian", 2, "#10b981", 1.0, 0xa044a359a480e5ebULL},
    {"obsidian", 2, "#10b981", 1.2, 0x58ec853114e76c9dULL},
    {"obsidian", 2, "#123456", 1.0, 0x6cbfd9949bc8aab4ULL},
    {"obsidian", 2, "#123456", 1.2, 0xcbacac25cbf347c6ULL},
    {"velvet", 0, "", 1.0, 0x1f66b21b25068d9cULL},
    {"velvet", 0, "", 1.2, 0x099f5364216d9eaaULL},
    {"velvet", 0, "#10b981", 1.0, 0x82dfa083c0a0cb02ULL},
    {"velvet", 0, "#10b981", 1.2, 0xc2a53c765ad6beecULL},
    {"velvet", 0, "#123456", 1.0, 0xedadbd4bbf6d84a6ULL},
    {"velvet", 0, "#123456", 1.2, 0xf28044a43126f4dcULL},
    {"velvet", 1, "", 1.0, 0x8af27cc2febfb007ULL},
    {"velvet", 1, "", 1.2, 0x435d1be0e8235517ULL},
    {"velvet", 1, "#10b981", 1.0, 0x11008939b9797ac1ULL},
    {"velvet", 1, "#10b981", 1.2, 0x2d9f596cbe501f49ULL},
    {"velvet", 1, "#123456", 1.0, 0x81c64f6c4f7b3d17ULL},
    {"velvet", 1, "#123456", 1.2, 0xf2a9846e7e850167ULL},
    {"velvet", 2, "", 1.0, 0xa69399fc590d7151ULL},
    {"velvet", 2, "", 1.2, 0x85be7954f8e5b903ULL},
    {"velvet", 2, "#10b981", 1.0, 0x73d6aba73541d739ULL},
    {"velvet", 2, "#10b981", 1.2, 0x77daa30321dc0f93ULL},
    {"velvet", 2, "#123456", 1.0, 0xe9d3da406168d573ULL},
    {"velvet", 2, "#123456", 1.2, 0x0333f7403d06f4e9ULL},
    {"parchment", 0, "", 1.0, 0xab4642cf2fc74ffcULL},
    {"parchment", 0, "", 1.2, 0xcf4bcc9e2bc7f35aULL},
    {"parchment", 0, "#10b981", 1.0, 0xc5d2760edb81a408ULL},
    {"parchment", 0, "#10b981", 1.2, 0x3b1470b03e559572ULL},
    {"parchment", 0, "#123456", 1.0, 0x463e78ce324ad800ULL},
    {"parchment", 0, "#123456", 1.2, 0x910daac895ea55aeULL},
    {"parchment", 1, "", 1.0, 0x6ba7bbdaeecf841fULL},
    {"parchment", 1, "", 1.2, 0x04628bd942be1d03ULL},
    {"parchment", 1, "#10b981", 1.0, 0x6503fb372bc8c403ULL},
    {"parchment", 1, "#10b981", 1.2, 0x566595906e061457ULL},
    {"parchment", 1, "#123456", 1.0, 0x7b58a60001be99d1ULL},
    {"parchment", 1, "#123456", 1.2, 0xa126454b29a77d0dULL},
    {"parchment", 2, "", 1.0, 0x7859ab8a88fd5327ULL},
    {"parchment", 2, "", 1.2, 0x9e810e1434a05609ULL},
    {"parchment", 2, "#10b981", 1.0, 0x106729ba5733d94bULL},
    {"parchment", 2, "#10b981", 1.2, 0x26d5e658ea59c3edULL},
    {"parchment", 2, "#123456", 1.0, 0xeb80b80427cb8f87ULL},
    {"parchment", 2, "#123456", 1.2, 0x5883e1ee82952921ULL},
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
    {"obsidian", "radius 0", 0x2fad66bff61f266eULL},
    {"obsidian", "radius 4", 0x8690c33d68b86d06ULL},
    {"obsidian", "radius 8", 0x61779a2af59881ceULL},
    {"obsidian", "radius 12", 0xc89fcfb93d1161d0ULL},
    {"obsidian", "radius 16", 0x0ba6dbf837af505aULL},
    {"obsidian", "background image", 0x5aecdc3c24836bdcULL},
    {"obsidian", "own colours", 0xee39ee9fbecd5c8eULL},
    {"velvet", "radius 0", 0xcd6a8c2bb6fec1dcULL},
    {"velvet", "radius 4", 0x5accd90626292ed8ULL},
    {"velvet", "radius 8", 0x4b704e633f7068f8ULL},
    {"velvet", "radius 12", 0x1cf914af1eba0e1aULL},
    {"velvet", "radius 16", 0xb94caa3c804b7cecULL},
    {"velvet", "background image", 0x6290dcd60c3a1ceeULL},
    {"velvet", "own colours", 0x5a4534bfe8917330ULL},
    {"parchment", "radius 0", 0xadbf4a9e4a257f82ULL},
    {"parchment", "radius 4", 0x67a5ba1d00ed605aULL},
    {"parchment", "radius 8", 0x95356df63cb6417aULL},
    {"parchment", "radius 12", 0x57d67955901fbffcULL},
    {"parchment", "radius 16", 0x2a7879b6f6f70deaULL},
    {"parchment", "background image", 0x243caeb6573b946aULL},
    {"parchment", "own colours", 0xc173b07d3c6de3e8ULL},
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
