// Offscreen GUI smoke for the native Editor screen (#230).

#include <QApplication>
#include <QTableWidget>
#include <QComboBox>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QTabWidget>
#include <QTextBrowser>
#include <QUrl>
#include <iostream>
#include <vector>

#include "support/isolated_settings.hpp"
#include "screens/editor/register.hpp"
#include "screens/editor/editor_screen.hpp"

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);

  auto screen = rp::dashboard::editor::create_editor_screen();
  int failures = 0;
  auto check = [&](bool cond, const char* msg) {
    if (!cond) {
      std::cerr << "GUI SMOKE FAIL: " << msg << "\n";
      ++failures;
    }
  };
  check(screen->descriptor().id == "editor", "descriptor id");
  check(screen->widget() != nullptr, "widget exists");

  // #256 regression: the set combo displays names but every /sets/<key> route
  // (detail, edit, undo) keys by slug. A set whose display name has spaces and
  // capitals must resolve to its slug everywhere, never to the display name.
  rp::dashboard::editor::EditorWidget widget;
  widget.set_sets({{"my-set", "My Set"}, {"caps-and-spaces", "CAPS And Spaces"}});
  const auto combos = widget.findChildren<QComboBox*>();
  check(combos.size() >= 2, "job/set combos exist");
  QComboBox* set_box = combos.size() >= 2 ? combos.at(1) : nullptr;
  if (set_box) {
    check(set_box->count() == 3, "None + two sets");
    check(set_box->itemText(1) == "My Set", "combo shows display name");
    check(set_box->itemData(1).toString() == "my-set", "combo carries slug");
    set_box->setCurrentIndex(1);
    check(widget.current_set_id() == "my-set", "selected set resolves to slug");
    set_box->setCurrentIndex(2);
    check(widget.current_set_id() == "caps-and-spaces", "CAPS set resolves to slug");
    set_box->setCurrentIndex(0);
    check(widget.current_set_id().empty(), "None resolves to empty");
  } else {
    check(false, "set combo found");
  }

  rp::dashboard::NavigationRequest back;
  rp::dashboard::ScreenContext ctx;
  ctx.navigate = [&](const auto& to) { back = to; };
  screen->attach(ctx);
  screen->on_activated(rp::dashboard::ArtSelection{"set", "b.png", "kept", "aa"}.route("editor"));
  auto* routed = static_cast<rp::dashboard::editor::EditorWidget*>(screen->widget());
  routed->set_sets({{"set", "Test"}});
  routed->set_set_detail({"set", "Test", {{"b.png", "inbox"}, {"b.png", "kept", 8, 8, "aa"}}});
  routed->set_set_detail({"late", "Older", {}});
  check(routed->findChild<QTableWidget*>()->currentRow() == 1, "matched bucket, ignored older set");
  routed->findChild<QPushButton*>("backToCurate")->click();
  check(back.screen_id == "curate" && back.params["image"] == "b.png", "return to Curate");

  const auto tabs = widget.findChildren<QTabWidget*>();
  check(!tabs.isEmpty() && tabs.front()->count() == 2, "Images and Notes tabs");
  const auto notes = std::vector<rp::dashboard::editor::VaultNote>{
      {"1", "Simplex", "Simplex.md", "the method", {}, {}, ""},
      {"2", "Lecture", "Lecture.md", "See [[Simplex]] and $x^2$", {}, {"Simplex"}, ""},
  };
  widget.set_vault_notes(notes);
  widget.open_note(notes[1]);
  check(widget.current_note_id() == "2", "open note by value");
  check(widget.preview_html().find("katex-math") != std::string::npos, "math preview marks tex");
  auto* body_edit = widget.findChild<QPlainTextEdit*>();
  auto* math_browser = widget.findChild<QTextBrowser*>("mathPreview");
  check(body_edit != nullptr && math_browser != nullptr, "body editor and math preview exist");
  if (body_edit && math_browser) {
    body_edit->setPlainText(QStringLiteral("See [[Simplex]] and $\\alpha + \\frac{1}{2} \\in \\mathbb{R}$"));
    const QString rendered = math_browser->toPlainText();
    check(rendered.contains(QStringLiteral("\u03b1")) && rendered.contains(QStringLiteral("\u211d")),
          "live typing renders greek and blackboard math");
    emit math_browser->anchorClicked(QUrl(QStringLiteral("wikilink:Simplex")));
    check(widget.current_note_id() == "1", "clicking wikilink anchor opens note");
    widget.open_note(notes[1]);
  }
  const auto payload = widget.current_note_payload();
  check(payload.string_or("title") == "Lecture", "save payload title");
  auto* notes_list = widget.findChild<QListWidget*>("vaultNotesList");
  check(notes_list && notes_list->count() == 2, "vault notes list");
  widget.open_note_id("Simplex");
  check(widget.current_note_id() == "1", "open note by wiki title");
  auto* backs = widget.findChild<QListWidget*>("backlinksList");
  check(backs && backs->count() == 1, "backlinks from link list");

  if (failures == 0) std::cout << "editor_gui_smoke_test OK\n";
  return failures == 0 ? 0 : 1;
}
