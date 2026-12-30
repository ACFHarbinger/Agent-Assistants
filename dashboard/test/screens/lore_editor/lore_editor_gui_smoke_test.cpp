// Offscreen GUI smoke for the hand-written lore editor (#649).

#include <QApplication>
#include <iostream>

#include "support/isolated_settings.hpp"
#include "screens/lore_editor/lore_editor_screen.hpp"
#include "screens/lore_editor/register.hpp"

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);

  auto screen = rp::dashboard::lore_editor::create_lore_editor_screen();
  int failures = 0;
  auto check = [&](bool cond, const char* msg) {
    if (!cond) {
      std::cerr << "GUI SMOKE FAIL: " << msg << "\n";
      ++failures;
    }
  };
  check(screen->descriptor().id == "lore_editor", "descriptor id");
  check(screen->widget() != nullptr, "widget exists");

  rp::dashboard::lore_editor::LoreEditorWidget widget;
  check(widget.entry_id_edit() != nullptr, "entry id field");
  check(widget.entry_title_edit() != nullptr, "entry title field");
  check(widget.entry_body_edit() != nullptr, "entry body field");
  check(widget.link_from_edit() != nullptr, "link from field");
  check(widget.link_to_edit() != nullptr, "link to field");
  check(widget.link_relation_edit() != nullptr, "link relation field");

  widget.entry_id_edit()->setText(QStringLiteral("harbour"));
  widget.entry_title_edit()->setText(QStringLiteral("Harbour"));
  widget.entry_body_edit()->setPlainText(
      QStringLiteral("Cross typed this harbour note.\nclaim: harbour.region = north"));
  widget.link_from_edit()->setText(QStringLiteral("harbour"));
  widget.link_to_edit()->setText(QStringLiteral("quay"));
  widget.link_relation_edit()->setText(QStringLiteral("allied_with"));
  check(widget.entry_body_edit()->toPlainText().contains(QStringLiteral("Cross typed")),
        "typed entry stays as typed");

  rp::dashboard::lore_editor::Store planted;
  planted.notice = "Hand-written atlas only.";
  planted.entries.push_back({"harbour_north", "Harbour north",
                             "claim: harbour.region = north", "cross"});
  planted.entries.push_back({"harbour_south", "Harbour south",
                             "claim: harbour.region = south", "cross"});
  planted.flags.push_back({"claim_mismatch", "harbour", "region",
                           "harbour.region is written as north vs south"});
  planted.rewritten = false;
  widget.set_store(planted);
  check(widget.store().entries.size() == 2, "planted entries kept");
  check(widget.store().entries[0].body == "claim: harbour.region = north",
        "check display does not rewrite the entry");
  check(widget.flags_table() != nullptr && widget.flags_table()->rowCount() == 1,
        "planted mismatch is shown");
  check(!widget.store().rewritten, "store rewritten flag stays false");

  if (failures == 0) std::cout << "lore_editor_gui_smoke_test OK\n";
  return failures == 0 ? 0 : 1;
}
