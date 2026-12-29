#include <QApplication>
#include <QCheckBox>
#include <QLabel>
#include <QPushButton>
#include <QTest>

#include <iostream>

#include "screens/ballots/ballots_screen.hpp"
#include "support/isolated_settings.hpp"

using namespace rp::dashboard::ballots;

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);

  BallotHubWidget widget;
  widget.resize(1100, 720);
  widget.show();
  QTest::qWait(10);

  int checks = 0;
  int failures = 0;
  auto check = [&](bool cond, const char* msg) {
    ++checks;
    if (!cond) {
      std::cerr << "FAIL: " << msg << "\n";
      ++failures;
    }
  };

  auto* empty = widget.findChild<QLabel*>("ballotEmptyState");
  auto* ws = widget.findChild<QWidget*>("ballotWorkspace");
  check(empty != nullptr && empty->isVisible(), "empty state visible when no ballots");
  check(ws != nullptr && !ws->isVisible(), "workspace hidden when empty");

  // Load a synthetic card_bakeoff tags ballot and vote via trigger_choice
  BallotDetail detail;
  detail.slug = "card-bakeoff-tags";
  detail.kind = "card_bakeoff";
  detail.arm = "tags";
  detail.title = "Card Screen Bake-Off (tags)";
  detail.issue = "#468/#469/#470";
  detail.total = 2;
  detail.voted = 0;
  detail.remaining = 2;
  BallotItem item1;
  item1.item_id = "pair-1";
  item1.label = "Pair 1";
  item1.target_prop = "anchor and shield";
  item1.target_colour = "sapphire";
  BallotItem item2;
  item2.item_id = "pair-2";
  item2.label = "Pair 2";
  detail.items = {item1, item2};

  widget.apply_ballot_detail(detail);
  check(ws->isVisible() && !empty->isVisible(), "workspace visible with ballot loaded");
  check(widget.current_item_index() == 0, "starts on first unvoted item");

  widget.trigger_choice(0);
  check(widget.current_detail().voted == 1, "vote recorded locally");
  check(widget.current_detail().items[0].vote.has_value() &&
            widget.current_detail().items[0].vote->choice == "A",
        "choice A recorded");

  // Switch to tag_proposals ballot and verify draft checkbox visibility
  BallotDetail tp;
  tp.slug = "tag-proposals-tags";
  tp.kind = "tag_proposals";
  tp.title = "Tag-Proposal Labeling";
  tp.issue = "#516";
  tp.total = 1;
  BallotItem tp_item;
  tp_item.item_id = "c1:hair:blue_hair";
  tp_item.label = "c1 · blue_hair";
  tp_item.tag = "blue_hair";
  tp_item.field = "hair";
  tp_item.slot = "identity";
  tp_item.score = 0.88;
  tp_item.checked = true;
  tp.items = {tp_item};
  widget.apply_ballot_detail(tp);

  auto* draft_check = widget.findChild<QCheckBox*>("ballotIncludeDraft");
  check(draft_check != nullptr && draft_check->isVisible() && draft_check->isChecked(),
        "tag proposal draft checkbox shown and checked");

  std::cout << "ballots_gui_smoke_test: " << (checks - failures) << "/" << checks << " passed\n";
  return failures == 0 ? 0 : 1;
}
