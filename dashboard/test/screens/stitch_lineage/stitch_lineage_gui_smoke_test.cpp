// Offscreen GUI smoke for the read-only stitch lineage screen (#454).

#include <QApplication>
#include <iostream>

#include "support/isolated_settings.hpp"
#include "screens/stitch_lineage/register.hpp"
#include "screens/stitch_lineage/stitch_lineage_screen.hpp"

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);

  auto screen = rp::dashboard::stitch_lineage::create_stitch_lineage_screen();
  int failures = 0;
  auto check = [&](bool cond, const char* msg) {
    if (!cond) {
      std::cerr << "GUI SMOKE FAIL: " << msg << "\n";
      ++failures;
    }
  };
  check(screen->descriptor().id == "stitch_lineage", "descriptor id");
  check(screen->widget() != nullptr, "widget exists");

  rp::dashboard::stitch_lineage::StitchLineageWidget widget;
  check(widget.path_edit() != nullptr, "path field");
  check(widget.output_combo() != nullptr, "output combo");
  check(widget.history_table() != nullptr, "history table");
  check(widget.frames_table() != nullptr, "frames table");

  rp::dashboard::stitch_lineage::Store planted;
  planted.notice = "Read-only stitch lineage.";
  planted.wrote = false;
  planted.history.push_back(
      {"edit-1", "nudge", "2026-12-30T00:00:00+00:00", "reviewer-a", "close seam", "committed",
       "abc", 1});
  planted.has_lineage = true;
  planted.lineage.schema = "rp-stitch-lineage@1";
  planted.lineage.source_digest = "src";
  planted.lineage.review_state = "edited";
  planted.lineage.frames.push_back({"frame_00.png", "f0", 0, "1000"});
  widget.set_store(planted);
  check(widget.store().history.size() == 1, "planted history kept");
  check(widget.history_table()->rowCount() == 1, "history row shown");
  check(widget.frames_table()->rowCount() == 1, "lineage frame shown");
  check(!widget.store().wrote, "store wrote flag stays false");

  rp::dashboard::stitch_lineage::Store missing;
  missing.missing_output = true;
  missing.missing_history = true;
  missing.missing_lineage = true;
  widget.set_store(missing);
  check(widget.missing_label() != nullptr &&
            widget.missing_label()->text().contains(QStringLiteral("missing")),
        "missing files are shown");

  if (failures == 0) std::cout << "stitch_lineage_gui_smoke_test OK\n";
  return failures == 0 ? 0 : 1;
}
