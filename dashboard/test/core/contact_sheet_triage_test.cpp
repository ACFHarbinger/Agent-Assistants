#include "core/contact_sheet_triage.hpp"

#include <iostream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void check(bool cond, const std::string& msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    ++g_failures;
  }
}

}  // namespace

int main() {
  using rp::dashboard::ContactSheetTriage;
  using rp::dashboard::TriageAction;
  using rp::dashboard::TriageMark;
  using rp::dashboard::TriageRow;
  using rp::dashboard::kTriageKeyB;
  using rp::dashboard::kTriageKeyBracketLeft;
  using rp::dashboard::kTriageKeyBracketRight;
  using rp::dashboard::kTriageKeyH;
  using rp::dashboard::kTriageKeyK;
  using rp::dashboard::kTriageKeyU;
  using rp::dashboard::kTriageKeyZ;
  using rp::dashboard::kTriageUndoLimit;
  using rp::dashboard::triage_action_for_key;

  check(triage_action_for_key(kTriageKeyK, false, false) == TriageAction::Keep, "K is Keep");
  check(triage_action_for_key(kTriageKeyH, false, false) == TriageAction::Hide, "H is Hide");
  check(triage_action_for_key(kTriageKeyU, false, false) == TriageAction::Uncertain, "U is Uncertain");
  check(triage_action_for_key(kTriageKeyB, false, false) == TriageAction::Bridge, "B is Bridge");
  check(triage_action_for_key(kTriageKeyZ, false, false) == TriageAction::Undo, "Z is Undo");
  check(triage_action_for_key(kTriageKeyZ, true, false) == TriageAction::Undo, "Ctrl+Z is Undo");
  check(triage_action_for_key(kTriageKeyBracketLeft, false, false) == TriageAction::PrevShot,
        "[ is previous shot");
  check(triage_action_for_key(kTriageKeyBracketRight, false, false) == TriageAction::NextShot,
        "] is next shot");
  check(triage_action_for_key(kTriageKeyH, false, true) == TriageAction::ToggleHidden,
        "Shift+H shows hidden rows");
  check(triage_action_for_key(kTriageKeyK, true, false) == TriageAction::None,
        "Ctrl+K stays the command palette");

  ContactSheetTriage sheet;
  sheet.set_rows({
      {"a", "shot-2", TriageMark::Unmarked},
      {"b", "shot-1", TriageMark::Unmarked},
      {"c", "shot-1", TriageMark::Unmarked},
      {"d", "", TriageMark::Unmarked},
  });
  check(sheet.rows().size() == 4, "four rows");
  check(sheet.rows()[0].id == "a" && sheet.rows()[1].id == "b" && sheet.rows()[2].id == "c",
        "rows group by shot, keeping order inside a shot");
  check(sheet.shot_ids() == std::vector<std::string>({"shot-2", "shot-1", "ungrouped"}),
        "shot order follows first appearance after grouping");
  check(sheet.focused_id() == "a", "focus starts on the first grouped row");

  check(sheet.apply_action(TriageAction::Keep), "Keep the focused row");
  check(sheet.mark_of("a") == TriageMark::Keep, "focused row is Keep");
  check(sheet.apply(TriageMark::Hide, {"b", "c"}), "bulk Hide");
  check(sheet.hidden_ledger().size() == 2, "hidden rows stay in the ledger");
  check(sheet.visible_rows().size() == 2, "hidden rows leave the visible sheet");
  sheet.set_show_hidden(true);
  check(sheet.visible_rows().size() == 4, "Shift+H path can show hidden rows");
  check(sheet.restore_hidden("c"), "restore a hidden row");
  check(sheet.mark_of("c") == TriageMark::Keep, "restore marks Keep");
  check(sheet.undo(), "undo restore");
  check(sheet.mark_of("c") == TriageMark::Hide, "undo puts Hide back");
  check(sheet.undo(), "undo bulk Hide");
  check(sheet.mark_of("b") == TriageMark::Unmarked && sheet.mark_of("c") == TriageMark::Unmarked,
        "undo restores the whole bulk action");

  check(sheet.apply_action(TriageAction::Bridge, {"a"}), "Bridge the kept row");
  check(!ContactSheetTriage::composite_role(TriageMark::Bridge),
        "Bridge contributes no composite pixels");
  check(ContactSheetTriage::registration_role(TriageMark::Bridge),
        "Bridge stays available for registration");
  check(!ContactSheetTriage::registration_role(TriageMark::Hide),
        "Hide is out of registration too");

  check(sheet.focus_id("a"), "focus shot-2");
  check(sheet.next_shot(), "move to the next shot");
  check(sheet.focused_id() == "b", "] lands on shot-1");
  check(sheet.prev_shot(), "move to the previous shot");
  check(sheet.focused_id() == "a", "[ returns to shot-2");

  for (int i = 0; i < 25; ++i) {
    sheet.apply(i % 2 == 0 ? TriageMark::Uncertain : TriageMark::Keep, {"d"});
  }
  check(sheet.undo_depth() == kTriageUndoLimit, "undo keeps the last 20 actions");
  int undone = 0;
  while (sheet.undo()) ++undone;
  check(undone == 20, "undo stops after 20 steps");

  if (g_failures) {
    std::cerr << g_failures << " contact-sheet triage checks failed\n";
    return 1;
  }
  std::cout << "contact_sheet_triage_test: ok\n";
  return 0;
}
