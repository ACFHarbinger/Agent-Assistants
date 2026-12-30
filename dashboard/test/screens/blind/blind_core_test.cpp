// Qt-free ctest for the Blind screen core (#230).

#include <cstdlib>
#include <iostream>
#include <string>

#include "screens/blind/blind_model.hpp"
#include "screens/blind/best_of_four_model.hpp"
#include "core/json/json_lite.hpp"

using namespace rp::dashboard::blind;
using rp::dashboard::json_lite::Value;

namespace {

void expect(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    std::exit(1);
  }
}

}  // namespace

int main() {
  expect(choice_label(parse_choice("left")) == "Left", "choice label");
  expect(choice_value(parse_choice("cannot_tell")) == "cannot_tell", "choice value");
  expect(parse_choice("bogus") == Choice::CannotTell, "choice fallback");

  Value root;
  expect(rp::dashboard::json_lite::parse(R"({"packs": ["overseer-pack-v2", "other"]})", root), "packs parse");
  std::vector<std::string> packs;
  expect(parse_pack_list(root, packs) && packs.size() == 2 && packs[0] == "overseer-pack-v2", "pack list");

  expect(rp::dashboard::json_lite::parse(R"({
    "pack": "overseer-pack-v2", "pairs": ["p1", "p2"],
    "reviewers": [{"name": "afonso", "submitted": true}],
    "revealed": false, "choices": ["left", "right"]
  })", root), "info parse");
  PackInfo info;
  expect(parse_pack_info(root, info) && info.pairs.size() == 2, "pack info");
  expect(info.reviewers.size() == 1 && info.reviewers[0].submitted, "reviewers");

  expect(rp::dashboard::json_lite::parse(R"({
    "exists": true, "submitted": false, "criteria": ["seam", "ghost"],
    "picks": {"p1": {"choice": "left", "note": "n", "criteria": {"seam": "right"}}}
  })", root), "review parse");
  ReviewDraft review;
  expect(parse_review(root, review) && review.exists && !review.submitted, "review flags");
  expect(review.criteria.size() == 2, "review criteria");
  expect(review.picks.at("p1").choice == Choice::Left, "pick choice");
  expect(review.picks.at("p1").criteria.at("seam") == Choice::Right, "pick criteria");

  expect(rp::dashboard::json_lite::parse(R"({
    "pairs": [{"pair": "p1", "left_is": "asp", "variant": "v0", "seed": "s1"}],
    "counts": {"left": {"p1": 3}}, "reviewers": ["afonso"], "csv": "a,b\n", "note": "n"
  })", root), "reveal parse");
  Reveal reveal;
  expect(parse_reveal(root, reveal) && reveal.pairs.size() == 1, "reveal pairs");
  expect(reveal.counts.at("left").at("p1") == 3, "reveal counts");
  expect(reveal.csv == "a,b\n", "reveal csv");

  Pick p;
  p.choice = Choice::Right;
  expect(review.picks.at("p1").sha256.empty() && !review.picks.at("p1").wrong_for_character,
         "legacy picks have no digest or character flag");
  p.note = "cleaner seams";
  p.sha256 = std::string(64, 'b');
  p.wrong_for_character = true;
  p.criteria["seam"] = Choice::Right;
  const Value payload = build_review_payload("afonso", {"seam"}, {{"p1", p}}, true);
  expect(payload.string_or("reviewer") == "afonso", "payload reviewer");
  expect(payload.bool_or("submit") == true, "payload submit");
  const auto* picks = payload.find("picks");
  expect(picks && picks->find("p1")->string_or("choice") == "right", "payload pick");
  expect(picks->find("p1")->find("criteria")->string_or("seam") == "right", "payload criteria");

  ReviewDraft roundtrip;
  expect(parse_review(payload, roundtrip), "review round trip");
  expect(roundtrip.picks.at("p1").sha256 == p.sha256 &&
             roundtrip.picks.at("p1").wrong_for_character &&
             roundtrip.picks.at("p1").choice == Choice::Right,
         "pair digest and character flag survive independently of the choice");

  expect(url_encode("a b&c") == "a%20b%26c", "url encode");
  expect(url_encode("ok-tag_1.0~") == "ok-tag_1.0~", "url encode safe");

  // Fixture values from control/test/test_blind_bt.py post-reveal pack "demo".
  expect(rp::dashboard::json_lite::parse(R"({
    "pack": "demo", "revealed": true, "reviewers": ["alice", "bob"],
    "pairs": 2, "ties": 0, "n_outcomes": 4, "mle_exists": true, "connected": true,
    "separated": [], "unrated": [],
    "leaderboard": [
      {"item": "baseline", "rating": 0.0, "ci95": [-13.354211568571484, 13.26552908227499],
       "wins": 2, "losses": 2, "estimable": true},
      {"item": "variantA", "rating": 0.0, "ci95": [-18.945709076808928, 18.945709076808928],
       "wins": 1, "losses": 1, "estimable": true},
      {"item": "variantB", "rating": 0.0, "ci95": [-18.94570907680893, 18.94570907680893],
       "wins": 1, "losses": 1, "estimable": true}
    ]
  })", root), "leaderboard fixture parse");
  Leaderboard board;
  expect(parse_leaderboard(root, board) && board.pack == "demo" && board.revealed, "leaderboard pack");
  expect(board.n_outcomes == 4 && board.rows.size() == 3, "leaderboard counts");
  expect(board.rows[0].item == "baseline" && board.rows[0].wins == 2 && board.rows[0].losses == 2,
         "leaderboard baseline record");
  expect(board.rows[1].item == "variantA" && board.rows[1].wins == 1 && board.rows[1].losses == 1,
         "leaderboard variantA record");
  expect(board.rows[0].rating == 0.0 && board.rows[0].estimable, "leaderboard rating");

  expect(rp::dashboard::json_lite::parse(R"({
    "pack": "demo",
    "next_pair": {"left": "variantA", "right": "variantB", "gain": 46.720833,
                  "reason": "max p(1-p)*(var_left+var_right) plus few-votes exploration"}
  })", root), "next-pair fixture parse");
  NextPair suggested;
  expect(parse_next_pair(root, suggested) && suggested.has_pair && suggested.left == "variantA" &&
             suggested.right == "variantB",
         "next-pair names");
  expect(suggested.gain == 46.720833, "next-pair gain");

  expect(rp::dashboard::json_lite::parse(R"({
    "lines": 3, "files": 2, "verdicts": {"keep": 1, "maybe": 1, "reject": 0},
    "per_root": {"clips": 1, "concepts": 1}, "scored": 1, "mean_score": 4.0
  })", root), "verdicts fixture parse");
  VerdictSummary verdicts;
  expect(parse_verdict_summary(root, verdicts) && verdicts.files == 2 && verdicts.lines == 3,
         "verdict files");
  expect(verdicts.keep == 1 && verdicts.maybe == 1 && verdicts.reject == 0, "verdict counts");
  expect(verdicts.mean_score && *verdicts.mean_score == 4.0, "verdict mean score");

  const std::string hidden = format_pooled_results(false, &board, &verdicts, &suggested);
  expect(hidden == "Pooled results stay hidden until reveal.", "before-reveal text");
  expect(hidden.find("variantA") == std::string::npos && hidden.find("baseline") == std::string::npos,
         "before-reveal hides item names");

  const std::string shown = format_pooled_results(true, &board, &verdicts, &suggested);
  expect(shown.find("Pooled results · 4 comparisons") != std::string::npos, "fixture comparison count");
  expect(shown.find("baseline · 2 wins, 2 losses · 0.00") != std::string::npos, "fixture baseline row");
  expect(shown.find("variantA · 1 wins, 1 losses · 0.00") != std::string::npos, "fixture variantA row");
  expect(shown.find("Suggested comparison · variantA vs variantB") != std::string::npos,
         "fixture next pair");
  expect(shown.find("Library verdicts · 2 files · keep 1 · maybe 1 · reject 0 · mean score 4.00") !=
             std::string::npos,
         "fixture verdicts");

  expect(rp::dashboard::json_lite::parse(R"({
    "pack": "empty", "revealed": true, "reviewers": ["alice"],
    "pairs": 2, "ties": 2, "n_outcomes": 0, "mle_exists": false, "connected": true,
    "separated": [], "unrated": ["baseline", "variantA", "variantB"],
    "leaderboard": [
      {"item": "baseline", "rating": 0.0, "ci95": [0.0, 0.0], "wins": 0, "losses": 0, "estimable": false},
      {"item": "variantA", "rating": 0.0, "ci95": [0.0, 0.0], "wins": 0, "losses": 0, "estimable": false},
      {"item": "variantB", "rating": 0.0, "ci95": [0.0, 0.0], "wins": 0, "losses": 0, "estimable": false}
    ]
  })", root), "empty leaderboard parse");
  Leaderboard empty_board;
  expect(parse_leaderboard(root, empty_board) && empty_board.n_outcomes == 0, "empty leaderboard");
  expect(rp::dashboard::json_lite::parse(R"({
    "lines": 0, "files": 0, "verdicts": {"keep": 0, "maybe": 0, "reject": 0},
    "per_root": {}, "scored": 0, "mean_score": null
  })", root), "empty verdicts parse");
  VerdictSummary empty_verdicts;
  expect(parse_verdict_summary(root, empty_verdicts) && empty_verdicts.files == 0 &&
             !empty_verdicts.mean_score,
         "empty verdicts");
  expect(rp::dashboard::json_lite::parse(R"({"pack": "empty", "next_pair": null})", root),
         "empty next-pair parse");
  NextPair empty_next;
  expect(parse_next_pair(root, empty_next) && !empty_next.has_pair, "empty next-pair");
  const std::string empty_text =
      format_pooled_results(true, &empty_board, &empty_verdicts, &empty_next);
  expect(empty_text.find("No pooled comparisons yet.") != std::string::npos, "empty leaderboard text");
  expect(empty_text.find("baseline · 0 wins, 0 losses · Not enough comparisons") != std::string::npos,
         "empty leaderboard rows stay unranked");
  expect(empty_text.find("No further comparison suggested.") != std::string::npos, "empty next-pair text");
  expect(empty_text.find("No library verdicts yet.") != std::string::npos, "empty verdicts text");

  expect(rp::dashboard::json_lite::parse(R"({
    "sheet_id":"123e4567-e89b-12d3-a456-426614174000", "set_id":"set-a",
    "order":[1,2,3,4], "reject_reasons":["anatomy","detail"]
  })", root), "best-of-four sheet parse");
  FourSheet sheet;
  expect(parse_four_sheet(root, sheet) && sheet.sheet_id.size() == 36, "best-of-four ids");
  expect(sheet.order[3] == 4 && sheet.reject_reasons.size() == 2, "best-of-four controls");
  std::array<FourCandidate, 4> candidates;
  for (size_t i = 0; i < candidates.size(); ++i) {
    candidates[i] = {"run", "image.png", "recipe", static_cast<int64_t>(i + 1), 0.8};
  }
  const Value create = build_four_sheet_payload("set-a", candidates);
  expect(create.string_or("set_id") == "set-a", "best-of-four create set");
  const auto* rows = create.find("candidates");
  expect(rows && rows->is_array() && rows->arr_val.size() == 4, "best-of-four create candidates");
  expect(rows->arr_val[3].int_or("seed") == 4, "best-of-four create seed");
  expect(rows->arr_val[0].find("scores")->find("composite")->is_number(), "best-of-four score");
  Value next;
  FourNext queued;
  expect(rp::dashboard::json_lite::parse(R"({
    "sheet":{"sheet_id":"123e4567-e89b-12d3-a456-426614174000","set_id":"set-a",
             "order":[1,2,3,4],"reject_reasons":["anatomy"]},
    "progress":{"picked":3,"total":7}
  })", next), "next parse json");
  expect(parse_four_next(next, queued) && queued.has_sheet && queued.progress.picked == 3 &&
             queued.progress.total == 7, "next sheet and progress");
  expect(format_four_progress(queued.progress) == "Picked 3 / 7 sheets", "progress text");
  expect(rp::dashboard::json_lite::parse(R"({"sheet":null,"progress":{"picked":7,"total":7}})", next),
         "empty queue json");
  expect(parse_four_next(next, queued) && !queued.has_sheet && queued.progress.total == 7, "empty queue");
  expect(rp::dashboard::json_lite::parse(R"({"sheet":null,"progress":{"picked":9,"total":7}})", next) &&
             !parse_four_next(next, queued), "progress picked above total is rejected");
  expect(rp::dashboard::json_lite::parse(R"({"sheet":{"sheet_id":"x"},"progress":{"picked":0,"total":1}})", next) &&
             !parse_four_next(next, queued), "malformed sheet is rejected");
  expect(build_four_queue_payload(200).int_or("limit") == 200, "queue payload");
  std::string text;
  expect(rp::dashboard::json_lite::parse(
             R"({"created":12,"failed":0,"eligible_sets":12,"queue_picked":2,"queue_total":14})", next) &&
             format_four_queue_result(next, text) && text == "Added 12 sheets. Picked 2 / 14.", "queue result text");
  expect(rp::dashboard::json_lite::parse(
             R"({"created":0,"failed":0,"eligible_sets":0,"queue_picked":0,"queue_total":0})", next) &&
             format_four_queue_result(next, text) && text.find("T1-check") != std::string::npos,
         "queue result hints at T1 checks");
  const Value picked = build_four_pick_payload("sheet", "Cross", 0, "anatomy");
  expect(picked.string_or("reviewer") == "Cross" && picked.int_or("selected_slot") == 0,
         "best-of-four reject payload");
  expect(picked.string_or("reject_reason") == "anatomy", "best-of-four reject reason");

  Value reply;
  expect(rp::dashboard::json_lite::parse(R"({"pick_count":4,"win_reasons":["palette","hair",7,""]})", reply) &&
             parse_four_win_reasons(reply) == std::vector<std::string>({"palette", "hair"}),
         "a winning pick offers its reasons");
  expect(rp::dashboard::json_lite::parse(R"({"pick_count":4})", reply) && parse_four_win_reasons(reply).empty(),
         "reject-all and an older server offer no reasons");
  const Value reasons = build_four_reasons_payload("sheet", "Cross", {"palette"}, "left clip is gold");
  expect(reasons.string_or("sheet_id") == "sheet" && reasons.string_or("reviewer") == "Cross" &&
             reasons.string_or("note") == "left clip is gold", "win reasons payload");
  expect(reasons.find("reasons") && reasons.find("reasons")->arr_val.size() == 1 &&
             reasons.find("reasons")->arr_val[0].str_val == "palette", "win reasons payload values");

  std::cout << "blind_core_test OK\n";
  return 0;
}
