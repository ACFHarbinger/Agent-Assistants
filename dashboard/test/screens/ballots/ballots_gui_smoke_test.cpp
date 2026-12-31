#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QFrame>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QTest>

#include <iostream>

#include "screens/ballots/ballots_screen.hpp"
#include "support/isolated_settings.hpp"
#include "support/theme_switch.hpp"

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

  // Switch to answer_first ballot and verify gate -> submit -> side-by-side reveal
  BallotDetail af;
  af.slug = "answer-first-design";
  af.kind = "answer_first";
  af.kind_label = "Answer-First Design Gate";
  af.title = "HITL-DASH Design Questions";
  af.issue = "#642";
  af.answer_first = true;
  af.total = 1;
  af.remaining = 1;
  BallotItem af_item;
  af_item.item_id = "q-gate";
  af_item.label = "Answer-First Gate Policy";
  af_item.answer_first = true;
  af_item.revealed = false;
  af_item.sealed_proposal_count = 2;
  af_item.category = "design_question";
  af_item.prompt =
      "Should Ballots withhold agent proposals until Cross submits a non-empty answer?";
  af_item.context =
      "Prevents anchoring bias before Cross records independent design reasoning.";
  af_item.agent_proposals = {
      {"opt-1", "Claude Cross",
       "Withhold agent proposals on the server until JSONL stores a non-empty human_answer.",
       "Eliminates both visual and network anchoring before Cross commits an answer."},
      {"opt-2", "Grok Cross",
       "Hide proposals in the Qt panel while allowing quick-skip on urgent items.",
       "Trades strict blinding for faster triage during release crunches."},
  };
  af.items = {af_item};

  BallotListState af_list;
  af_list.total_ballots = 1;
  af_list.ballots.push_back({af.slug, af.kind, af.kind_label, "", af.title, af.issue, 1, 0, 1, "pending"});
  widget.apply_ballot_list(af_list);
  widget.apply_ballot_detail(af);
  widget.resize(1280, 800);
  QTest::qWait(10);

  auto* af_box = widget.findChild<QWidget*>("ballotAnswerFirstBox");
  auto* img_box = widget.findChild<QWidget*>("ballotImageCompareBox");
  auto* answer_edit = widget.findChild<QPlainTextEdit*>("ballotHumanAnswerEdit");
  auto* submit_btn = widget.findChild<QPushButton*>("ballotSubmitAnswer");
  auto* sealed_lbl = widget.findChild<QLabel*>("ballotAgentSealedNotice");
  auto* agent_scroll = widget.findChild<QScrollArea*>("ballotAgentScroll");
  auto* choice1 = widget.findChild<QPushButton*>("ballotChoice_1");

  check(af_box != nullptr && af_box->isVisible(), "answer_first panel visible");
  check(img_box != nullptr && !img_box->isVisible(), "image compare hidden when no images");
  check(answer_edit != nullptr && answer_edit->toPlainText().isEmpty(),
        "human answer editor starts empty (no auto-fill)");
  check(submit_btn != nullptr && !submit_btn->isEnabled(), "submit disabled while empty");
  check(widget.is_current_item_locked(), "answer gate locked initially");
  check(sealed_lbl != nullptr && sealed_lbl->isVisible(), "sealed notice visible before submit");
  check(agent_scroll != nullptr && !agent_scroll->isVisible(),
        "agent proposals hidden before submit");
  check(choice1 != nullptr && !choice1->isEnabled(), "vote choices disabled before submit");

  // Whitespace-only input must remain blocked
  answer_edit->setPlainText("   \n  ");
  QTest::qWait(5);
  check(!submit_btn->isEnabled(), "submit stays disabled for whitespace-only answer");
  widget.trigger_choice(0);
  check(widget.current_detail().voted == 0, "locked trigger_choice does not record vote");

  // Clear back to empty for clean locked-state screenshot if requested
  answer_edit->clear();
  QTest::qWait(10);
  const QString shot_dir = qEnvironmentVariable("RP_BALLOTS_SHOT_DIR");
  if (!shot_dir.isEmpty()) {
    rp::dashboard::test::switch_theme(&widget, "velvet");
    QTest::qWait(10);
    widget.grab().save(QDir(shot_dir).filePath("ballots_answer_first_locked.png"));
  }

  // Enter Cross's own answer and click Submit & Reveal
  answer_edit->setPlainText(
      "Withhold proposals server-side until a non-empty answer is persisted, so priors stay clean.");
  QTest::qWait(10);
  check(submit_btn->isEnabled(), "submit enabled with non-empty answer");
  submit_btn->click();
  QTest::qWait(10);

  check(!widget.is_current_item_locked(), "gate unlocked after submit");
  check(!sealed_lbl->isVisible(), "sealed notice hidden after reveal");
  check(agent_scroll->isVisible(), "agent proposals scroll visible after reveal");
  const auto proposal_cards = widget.findChildren<QFrame*>("ballotAgentProposalCard");
  check(proposal_cards.size() == 2, "two agent proposal cards rendered side-by-side");
  check(choice1->isEnabled(), "vote choices unlocked after reveal");

  if (!shot_dir.isEmpty()) {
    QTest::qWait(10);
    widget.grab().save(QDir(shot_dir).filePath("ballots_answer_first_revealed.png"));
  }

  choice1->click();
  QTest::qWait(10);
  check(widget.current_detail().voted == 1, "vote recorded after reveal");
  check(widget.current_detail().items[0].vote.has_value() &&
            widget.current_detail().items[0].vote->choice == "mine",
        "choice 'mine' recorded after reveal");

  std::cout << "ballots_gui_smoke_test: " << (checks - failures) << "/" << checks << " passed\n";
  return failures == 0 ? 0 : 1;
}
