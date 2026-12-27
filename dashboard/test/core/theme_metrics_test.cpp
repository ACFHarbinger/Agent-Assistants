// The sizes a theme hands out: text follows the text scale; control padding, row height and
// layout gaps follow the density; corners follow the corner choice; the stylesheet says the same.
#include <iostream>
#include <map>
#include <string>

#include "core/theme.hpp"
#include "core/theme_metrics.hpp"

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

using Metrics = std::map<std::string, int>;

void expect(const Metrics& got, const Metrics& want, const std::string& label) {
  for (const auto& [name, value] : want) {
    const auto it = got.find(name);
    check(it != got.end() && it->second == value,
          label + ": " + name + " is " + std::to_string(value) +
              (it == got.end() ? " (missing)" : ", got " + std::to_string(it->second)));
  }
}

void test_defaults() {
  const Metrics m = resolved_metrics(ThemeOptions{});
  expect(m,
         {{"fs_micro", 10}, {"fs_caption", 11}, {"fs_small", 12}, {"fs_body", 13},
          {"fs_title", 16}, {"fs_display", 22}},
         "type scale at 100%");
  expect(m,
         {{"space_xxs", 2}, {"space_xs", 4}, {"space_sm", 6}, {"space_md", 8},
          {"space_lg", 10}, {"space_xl", 12}, {"space_xxl", 16}, {"space_xxxl", 24}},
         "spacing scale");
  expect(m,
         {{"row_height", 34}, {"btn_pad_v", 6}, {"btn_pad_h", 13}, {"input_pad_v", 5},
          {"input_pad_h", 10}, {"card_pad", 14}},
         "controls at Comfortable");
  expect(m, {{"radius_xs", 4}, {"radius_sm", 6}, {"radius_md", 8}, {"focus_width", 2}},
         "corners and the focus ring");
  check(m.size() == 25, "25 sizes, all listed here (" + std::to_string(m.size()) + ")");
  for (const auto& [name, value] : m) check(value >= 0, name + " is not negative");
  for (const auto& name : metric_names()) check(m.count(name) == 1, name + " is a listed name with a value");
  check(metric_names().size() == m.size(), "the name list and the table agree");
}

void test_text_scale() {
  ThemeOptions o;
  o.font_scale = 2.0;
  Metrics m = resolved_metrics(o);
  expect(m, {{"fs_micro", 20}, {"fs_caption", 22}, {"fs_small", 24}, {"fs_body", 26},
             {"fs_title", 32}, {"fs_display", 44}},
         "type scale at 200%");
  expect(m, {{"row_height", 34}, {"btn_pad_v", 6}, {"space_md", 8}, {"radius_md", 8}},
         "the text scale leaves padding, gaps and corners alone");
  o.font_scale = 0.85;
  m = resolved_metrics(o);
  // 8.5 rounds to 9 and 11.05 to 11: to the nearest pixel, never below 8.
  expect(m, {{"fs_micro", 9}, {"fs_caption", 9}, {"fs_small", 10}, {"fs_body", 11},
             {"fs_title", 14}, {"fs_display", 19}},
         "type scale at 85%");
  o.font_scale = 9.0;  // out of range: clamped to 200%
  expect(resolved_metrics(o), {{"fs_body", 26}}, "an out-of-range text scale is clamped");
}

void test_density() {
  ThemeOptions o;
  o.density = UiDensity::Compact;
  expect(resolved_metrics(o),
         {{"row_height", 26}, {"btn_pad_v", 4}, {"btn_pad_h", 9}, {"input_pad_v", 3},
          {"input_pad_h", 6}, {"card_pad", 10}, {"radius_md", 6}, {"radius_sm", 4},
          {"radius_xs", 2}, {"fs_body", 13}},
         "Compact");
  expect(resolved_metrics(o),
         {{"space_xxs", 1}, {"space_xs", 2}, {"space_sm", 3}, {"space_md", 4},
          {"space_lg", 5}, {"space_xl", 6}, {"space_xxl", 8}, {"space_xxxl", 12}},
         "gaps at Compact");
  o.density = UiDensity::Spacious;
  expect(resolved_metrics(o),
         {{"row_height", 42}, {"btn_pad_v", 9}, {"btn_pad_h", 16}, {"input_pad_v", 8},
          {"input_pad_h", 13}, {"card_pad", 18}, {"radius_md", 10}, {"radius_sm", 8},
          {"radius_xs", 6}},
         "Spacious");
  expect(resolved_metrics(o),
         {{"space_xxs", 3}, {"space_xs", 6}, {"space_sm", 9}, {"space_md", 12},
          {"space_lg", 15}, {"space_xl", 18}, {"space_xxl", 24}, {"space_xxxl", 36}},
         "gaps at Spacious");

  check(gap_percent(UiDensity::Compact) == 50 && gap_percent(UiDensity::Comfortable) == 100 &&
            gap_percent(UiDensity::Spacious) == 150,
        "half, whole, and one and a half");
  check(density_gap(9, 50) == 5 && density_gap(5, 50) == 3 && density_gap(9, 150) == 14 && density_gap(9, 100) == 9,
        "a gap that is no step goes to the nearest pixel");
  check(density_gap(1, 50) == 1, "a gap never closes");
  check(density_gap(0, 150) == 0 && density_gap(-1, 50) == -1, "no gap stays none, and so does one that is not set");

  // Whatever the numbers become: a larger name is a larger gap at every density, so two
  // steps never collapse into one, and a roomier density never makes a gap smaller.
  const char* const steps[] = {"space_xxs", "space_xs", "space_sm", "space_md",
                               "space_lg",  "space_xl", "space_xxl", "space_xxxl"};
  Metrics tighter;
  for (const UiDensity density : {UiDensity::Compact, UiDensity::Comfortable, UiDensity::Spacious}) {
    o.density = density;
    const Metrics m = resolved_metrics(o);
    for (size_t i = 1; i < std::size(steps); ++i) {
      check(m.at(steps[i]) > m.at(steps[i - 1]),
            std::string(steps[i]) + " is larger than " + steps[i - 1] + " at " + density_id(density));
    }
    for (const char* step : steps) {
      check(tighter.empty() || m.at(step) >= tighter.at(step),
            std::string(step) + " does not shrink at " + density_id(density));
    }
    tighter = m;
  }
}

void test_corner_choice() {
  ThemeOptions o;
  o.corner_radius = 0;
  expect(resolved_metrics(o), {{"radius_md", 0}, {"radius_sm", 0}, {"radius_xs", 0}}, "square corners");
  o.corner_radius = 16;
  expect(resolved_metrics(o), {{"radius_md", 16}, {"radius_sm", 14}, {"radius_xs", 12}}, "corner 16");
  o.corner_radius = 4;
  o.density = UiDensity::Spacious;
  expect(resolved_metrics(o), {{"radius_md", 4}, {"radius_sm", 2}, {"radius_xs", 0}},
         "a chosen corner beats the density's");
}

// The sheet takes its sizes from the same table, so a screen that asks for a size gets what
// the sheet drew.
void test_stylesheet_agrees() {
  for (const double scale : {0.85, 1.0, 1.5, 2.0}) {
    for (const UiDensity density : {UiDensity::Compact, UiDensity::Comfortable, UiDensity::Spacious}) {
      ThemeOptions o;
      o.font_scale = scale;
      o.density = density;
      const Metrics m = resolved_metrics(o);
      const std::string qss = stylesheet_for_theme(o);
      const auto px = [&m](const char* name) { return std::to_string(m.at(name)) + "px"; };
      const std::string at = " at " + std::to_string(scale) + ", density " + density_id(density);
      check(qss.find("color: " + resolved_palette(o).at("text") + "; font-size: " + px("fs_body") + ";") !=
                std::string::npos,
            "the window's text is fs_body" + at);
      check(qss.find("QLabel[caption=\"true\"] { font-size: " + px("fs_caption") + "; }") != std::string::npos,
            "captions are fs_caption" + at);
      check(qss.find("padding: " + px("btn_pad_v") + " " + px("btn_pad_h") + "; border-radius: " +
                     px("radius_sm") + "; font-weight: 600;") != std::string::npos,
            "buttons use btn_pad and radius_sm" + at);
      check(qss.find("min-height: " + px("row_height")) != std::string::npos, "rows are row_height" + at);
      check(qss.find("QPushButton:focus { border: " + px("focus_width") + " solid ") != std::string::npos,
            "the focus ring is focus_width" + at);
      check(qss.find('@') == std::string::npos, "no size or colour name is left unreplaced" + at);
    }
  }
}

}  // namespace

int main() {
  test_defaults();
  test_text_scale();
  test_density();
  test_corner_choice();
  test_stylesheet_agrees();
  std::cout << "theme_metrics_tests: " << (g_checks - g_failures) << "/" << g_checks << " passed\n";
  return g_failures == 0 ? 0 : 1;
}
