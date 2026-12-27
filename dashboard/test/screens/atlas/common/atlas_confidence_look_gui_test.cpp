// What the inspector's chips, the avatars' rims, the building viewer's chips and the map's
// pins make of a record's confidence word. The three helpers read one table now; this holds
// each to the text and the colour it gave when it carried its own values.

#include <QColor>
#include <QString>

#include <cstdio>
#include <string>

#include "screens/atlas/buildings/atlas_building_viewer_detail.hpp"
#include "screens/atlas/map/atlas_map_widget_detail.hpp"
#include "screens/atlas/shell/atlas_screen_detail.hpp"

namespace {

int g_failures = 0;

void same(const QString& got, const QString& want, const char* what) {
  if (got == want) return;
  ++g_failures;
  std::fprintf(stderr, "FAIL: %s\n  got  %s\n  want %s\n", what, qPrintable(got), qPrintable(want));
}

void test_inspector_chips() {
  using namespace rp::dashboard::atlas_shell::detail_atlas_screen;
  const QString overseer = chip_style("#3a2b12", "#f6d37b", "#d9a74a", false);
  const QString doc = chip_style("#18332a", "#8ae6c1", "#3e9b78", false);
  const QString drafted = chip_style("#152d36", "#8ee2f7", "#48b6d4", true);
  const QString inferred = chip_style("#3b2312", "#f7ba74", "#e38b3b", true);
  const QString open = chip_style("#2d2220", "#d4c3b3", "#8c7565", true);
  same(confidence_chip_style("overseer"), overseer, "chip: overseer");
  same(confidence_chip_style("overseer_reviewed"), overseer, "chip: overseer_reviewed");
  same(confidence_chip_style("Overseer"), overseer, "chip: case is ignored");
  same(confidence_chip_style("doc"), doc, "chip: doc");
  same(confidence_chip_style("drafted"), drafted, "chip: drafted");
  same(confidence_chip_style("inferred"), inferred, "chip: inferred");
  same(confidence_chip_style("open"), open, "chip: open");
  same(confidence_chip_style(""), open, "chip: no word");
  same(confidence_chip_style(" drafted"), open, "chip: a blank is not ignored");
  same(overseer,
       "QLabel { background: #3a2b12; color: #f6d37b; border: 1px solid #d9a74a; "
       "border-radius: 9px; padding: 2px 8px; font-weight: bold; font-size: 11px; }",
       "chip: the whole rule");
}

void test_rims() {
  using namespace rp::dashboard::atlas_shell::detail_atlas_screen;
  same(confidence_rim_color("overseer").name(QColor::HexArgb), "#ffe5b254", "rim: overseer");
  same(confidence_rim_color("overseer_reviewed").name(QColor::HexArgb), "#ffe5b254", "rim: overseer_reviewed");
  same(confidence_rim_color("DOC").name(QColor::HexArgb), "#ff5ed4a4", "rim: doc, case ignored");
  same(confidence_rim_color("drafted").name(QColor::HexArgb), "#ff5ac6e4", "rim: drafted");
  same(confidence_rim_color("inferred").name(QColor::HexArgb), "#ffee9442", "rim: inferred");
  same(confidence_rim_color("open").name(QColor::HexArgb), "#ff9e9084", "rim: open");
  same(confidence_rim_color("").name(QColor::HexArgb), "#ff9e9084", "rim: no word");
}

void test_building_viewer_chips() {
  using rp::dashboard::atlas_buildings::detail_building_viewer::conf_chip_style;
  const QString tail = QStringLiteral(" border-radius: 8px; padding: 2px 8px; font-size: 10px; font-weight: 600;");
  const QString overseer = QStringLiteral("background: #3a2b12; color: #f6d37b; border: 1px solid #d9a74a;") + tail;
  const QString drafted = QStringLiteral("background: #152d36; color: #8ee2f7; border: 1px dashed #48b6d4;") + tail;
  const QString inferred = QStringLiteral("background: #3b2312; color: #f7ba74; border: 1px dashed #e38b3b;") + tail;
  const QString open = QStringLiteral("background: #2d2220; color: #d4c3b3; border: 1px dashed #8c7565;") + tail;
  same(conf_chip_style("overseer"), overseer, "viewer: overseer");
  same(conf_chip_style("overseer_reviewed"), overseer, "viewer: overseer_reviewed");
  same(conf_chip_style("drafted"), drafted, "viewer: drafted");
  same(conf_chip_style("  Drafted "), drafted, "viewer: blanks and case are ignored here");
  same(conf_chip_style("inferred"), inferred, "viewer: inferred");
  same(conf_chip_style("open"), open, "viewer: open");
  same(conf_chip_style("unknown"), open, "viewer: an unknown word");
  same(conf_chip_style("doc"), open, "viewer: doc has no look of its own here");
}

void test_pins() {
  using namespace rp::dashboard::atlas::detail_atlas_map_widget;
  same(color_overseer_fill().name(QColor::HexArgb), "#ffe3b857", "pin: overseer fill");
  same(color_overseer_rim().name(QColor::HexArgb), "#ff1c1610", "pin: overseer rim");
  same(color_doc_rim().name(QColor::HexArgb), "#ff56c492", "pin: doc rim");
  same(color_draft_ring().name(QColor::HexArgb), "#ff7ed6e8", "pin: drafted ring");
  same(color_inferred_fill().name(QColor::HexArgb), "#d2e07a5f", "pin: inferred fill, alpha 210");
  same(color_inferred_rim().name(QColor::HexArgb), "#fff6ad78", "pin: inferred rim");
  same(color_open_fill().name(QColor::HexArgb), "#dc9c88d6", "pin: open fill, alpha 220");
}

}  // namespace

int main() {
  test_inspector_chips();
  test_rims();
  test_building_viewer_chips();
  test_pins();
  if (g_failures != 0) {
    std::fprintf(stderr, "%d check(s) failed\n", g_failures);
    return 1;
  }
  std::printf("atlas_confidence_look_gui_tests: ok\n");
  return 0;
}
