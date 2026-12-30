// Offscreen GUI smoke for HITL-DASH hints, not solutions (#657).

#include <QApplication>
#include <iostream>

#include "support/isolated_settings.hpp"
#include "screens/hints/hints_screen.hpp"
#include "screens/hints/register.hpp"

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);

  auto screen = rp::dashboard::hints::create_hints_screen();
  int failures = 0;
  auto check = [&](bool cond, const char* msg) {
    if (!cond) {
      std::cerr << "GUI SMOKE FAIL: " << msg << "\n";
      ++failures;
    }
  };
  check(screen->descriptor().id == "hints", "descriptor id");
  check(screen->widget() != nullptr, "widget exists");

  rp::dashboard::hints::HintsWidget widget;
  check(widget.item_id_edit() != nullptr, "item id field");
  check(widget.item_title_edit() != nullptr, "item title field");
  check(widget.attempt_edit() != nullptr, "attempt field");
  check(widget.request_hint_button() != nullptr, "request hint button");
  check(widget.hint_label() != nullptr, "hint label");

  widget.item_id_edit()->setText(QStringLiteral("issue-657"));
  widget.item_title_edit()->setText(QStringLiteral("Hints, not solutions"));
  widget.attempt_edit()->setPlainText(QStringLiteral("Cross wrote this.\nfailing check: red\n"));
  check(widget.attempt_edit()->toPlainText().contains(QStringLiteral("Cross wrote")),
        "typed attempt stays as typed");
  check(widget.hint_label()->text().contains(QStringLiteral("hidden")),
        "hint starts hidden");

  rp::dashboard::hints::Store hidden;
  hidden.notice = "Hints, not solutions.";
  hidden.items.push_back({});
  hidden.items[0].id = "issue-657";
  hidden.items[0].title = "Hints, not solutions";
  hidden.items[0].marked_by = "cross";
  hidden.items[0].attempt = "Cross wrote this.\nfailing check: red\n";
  hidden.items[0].status = "submitted";
  hidden.items[0].hint_requested = false;
  hidden.items[0].hint_hidden = true;
  hidden.items[0].hint = "should not appear yet";
  widget.set_store(hidden);
  check(widget.hint_label()->text().contains(QStringLiteral("hidden")),
        "hint stays hidden until requested");
  check(!widget.hint_label()->text().contains(QStringLiteral("should not appear yet")),
        "hidden hint text is not shown");
  check(widget.store().items[0].attempt == "Cross wrote this.\nfailing check: red\n",
        "attempt kept unchanged");

  rp::dashboard::hints::Store revealed = hidden;
  revealed.items[0].hint_requested = true;
  revealed.items[0].hint_hidden = false;
  revealed.items[0].hint = "A failing check is named. Read that check before changing anything else.";
  revealed.items[0].review_requested = true;
  revealed.items[0].review.summary = "Review of Cross's attempt. No patch is included.";
  revealed.items[0].review.findings.push_back(
      {"failing_check", "The attempt names a failing check."});
  widget.set_store(revealed);
  check(widget.hint_label()->text().contains(QStringLiteral("failing check")),
        "requested hint is shown");
  check(!rp::dashboard::hints::contains_patch(widget.hint_label()->text().toStdString()),
        "shown hint is not a patch");
  check(widget.review_table() != nullptr && widget.review_table()->rowCount() == 1,
        "review finding is shown");
  check(!widget.store().patched, "store patched flag stays false");

  if (failures == 0) std::cout << "hints_gui_smoke_test OK\n";
  return failures == 0 ? 0 : 1;
}
