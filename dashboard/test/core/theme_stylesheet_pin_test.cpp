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

// One sheet each. Last recorded for the label tones, image placeholders and Review cells.
const Stock kStock[] = {
    {"obsidian", 0, "", 1.0, 0x4f6790a82beae06fULL},
    {"obsidian", 0, "", 1.2, 0x2f0006d7672dfc6dULL},
    {"obsidian", 0, "#10b981", 1.0, 0x62f53ff83374df66ULL},
    {"obsidian", 0, "#10b981", 1.2, 0x8e3bfff4b47bdb38ULL},
    {"obsidian", 0, "#123456", 1.0, 0x0ad55e2d84d62cc5ULL},
    {"obsidian", 0, "#123456", 1.2, 0xf2b758468ebac90bULL},
    {"obsidian", 1, "", 1.0, 0x59a370c5822f7542ULL},
    {"obsidian", 1, "", 1.2, 0xaedd6b1f89a12eaaULL},
    {"obsidian", 1, "#10b981", 1.0, 0xd975aae8b0679629ULL},
    {"obsidian", 1, "#10b981", 1.2, 0xf94fe5ca2cee1ffdULL},
    {"obsidian", 1, "#123456", 1.0, 0xa4b0d0f1cb53e4aeULL},
    {"obsidian", 1, "#123456", 1.2, 0x5f73c58febc77d62ULL},
    {"obsidian", 2, "", 1.0, 0xb8c1e840f9785824ULL},
    {"obsidian", 2, "", 1.2, 0x398e0d81dc61b050ULL},
    {"obsidian", 2, "#10b981", 1.0, 0x03fdc6801f798b3bULL},
    {"obsidian", 2, "#10b981", 1.2, 0xfc7d539706b18dd3ULL},
    {"obsidian", 2, "#123456", 1.0, 0x4f7a7e8853c23298ULL},
    {"obsidian", 2, "#123456", 1.2, 0x00b07455bbb3c934ULL},
    {"velvet", 0, "", 1.0, 0x253c189704409044ULL},
    {"velvet", 0, "", 1.2, 0x2c1b39b621592e0aULL},
    {"velvet", 0, "#10b981", 1.0, 0x509f2061eb9cb2baULL},
    {"velvet", 0, "#10b981", 1.2, 0x0f2fe7460f2c2138ULL},
    {"velvet", 0, "#123456", 1.0, 0xaca85dddd50e603cULL},
    {"velvet", 0, "#123456", 1.2, 0xaae8e0079b90a256ULL},
    {"velvet", 1, "", 1.0, 0xe2268060835e0b21ULL},
    {"velvet", 1, "", 1.2, 0x65c9d2f532fdfe49ULL},
    {"velvet", 1, "#10b981", 1.0, 0x04aeb0a9f9f6f77bULL},
    {"velvet", 1, "#10b981", 1.2, 0x31408af3e69eeaefULL},
    {"velvet", 1, "#123456", 1.0, 0x8ba4cf2e62bd697bULL},
    {"velvet", 1, "#123456", 1.2, 0x68cfde49edc773a3ULL},
    {"velvet", 2, "", 1.0, 0xe5446b3211196711ULL},
    {"velvet", 2, "", 1.2, 0xcebe3055f4be5165ULL},
    {"velvet", 2, "#10b981", 1.0, 0xd1a415da659c132dULL},
    {"velvet", 2, "#10b981", 1.2, 0x076500ce4998a689ULL},
    {"velvet", 2, "#123456", 1.0, 0xa2c7339d96798909ULL},
    {"velvet", 2, "#123456", 1.2, 0x9a16c0f7e31be9c5ULL},
    {"parchment", 0, "", 1.0, 0x975f25e550554becULL},
    {"parchment", 0, "", 1.2, 0x737eced58b79825aULL},
    {"parchment", 0, "#10b981", 1.0, 0x4a075c41bc5bce06ULL},
    {"parchment", 0, "#10b981", 1.2, 0x3a67f4b67419dac0ULL},
    {"parchment", 0, "#123456", 1.0, 0xb131c3553291bf8cULL},
    {"parchment", 0, "#123456", 1.2, 0xfac9772a1a7adaaaULL},
    {"parchment", 1, "", 1.0, 0x2c70d8dc4b3fc999ULL},
    {"parchment", 1, "", 1.2, 0x998f2cf1899fc8b5ULL},
    {"parchment", 1, "#10b981", 1.0, 0xe69ca9990cac6effULL},
    {"parchment", 1, "#10b981", 1.2, 0x4005c07f0d157f03ULL},
    {"parchment", 1, "#123456", 1.0, 0x5f918d61f55ca6afULL},
    {"parchment", 1, "#123456", 1.2, 0xe85893ba303f0637ULL},
    {"parchment", 2, "", 1.0, 0x6ec096f6488a7e1bULL},
    {"parchment", 2, "", 1.2, 0x8659ae9a157b768bULL},
    {"parchment", 2, "#10b981", 1.0, 0xec9dcfbc4d977409ULL},
    {"parchment", 2, "#10b981", 1.2, 0x1047a853ac032d41ULL},
    {"parchment", 2, "#123456", 1.0, 0xbfabfcf838fa60bbULL},
    {"parchment", 2, "#123456", 1.2, 0x8591eac3264b8533ULL},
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

// Each row is sweep(): every density at four text scales. Recorded on 2026-12-26, before the
// sizes moved into one table.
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
