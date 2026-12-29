#include "screens/ballots/ballots_model.hpp"

#include <iostream>
#include <string>

using namespace rp::dashboard::ballots;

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

void test_parse_list_and_filter() {
  const std::string json = R"json({
    "total_ballots": 4,
    "families": [
      {"kind": "card_bakeoff", "label": "Card-Screen Bake-Off", "issue": "#468/#469/#470", "ballots": 1, "total_items": 12, "voted_items": 3},
      {"kind": "identity_pilot", "label": "Identity Pilot", "issue": "#477", "ballots": 1, "total_items": 12, "voted_items": 0},
      {"kind": "same_char_trial", "label": "Same-Character Trial", "issue": "#521", "ballots": 1, "total_items": 30, "voted_items": 10},
      {"kind": "tag_proposals", "label": "Tag-Proposal Labeling", "issue": "#516", "ballots": 1, "total_items": 150, "voted_items": 0}
    ],
    "ballots": [
      {"slug": "card-bakeoff-tags", "kind": "card_bakeoff", "kind_label": "Card-Screen Bake-Off", "arm": "tags", "title": "Card Screen Bake-Off (tags)", "issue": "#468/#469/#470", "total": 16, "voted": 0, "remaining": 16, "status": "pending"},
      {"slug": "identity-pilot-identity", "kind": "identity_pilot", "kind_label": "Identity Pilot", "arm": "identity", "title": "Rebuilt Identity Pilot", "issue": "#477", "total": 12, "voted": 0, "remaining": 12, "status": "pending"},
      {"slug": "same-char-trial-same-char", "kind": "same_char_trial", "kind_label": "Same-Character Trial", "arm": "same_char", "title": "Same-Character 30-Question Trial", "issue": "#521", "total": 30, "voted": 10, "remaining": 20, "status": "in_progress"},
      {"slug": "tag-proposals-tags", "kind": "tag_proposals", "kind_label": "Tag-Proposal Labeling", "arm": "tags", "title": "Tag-Proposal Labeling", "issue": "#516", "total": 150, "voted": 0, "remaining": 150, "status": "pending"}
    ]
  })json";
  const auto state = parse_ballot_list(json);
  check(state.total_ballots == 4, "total_ballots == 4");
  check(state.families.size() == 4, "four ballot families");
  check(state.ballots.size() == 4, "four ballot rows");

  const auto only_id = filter_ballots(state.ballots, "identity_pilot", "");
  check(only_id.size() == 1 && only_id[0].slug == "identity-pilot-identity", "family filter");

  const auto by_issue = filter_ballots(state.ballots, "all", "#521");
  check(by_issue.size() == 1 && by_issue[0].kind == "same_char_trial", "issue query filter");
}

void test_detail_navigation_and_payloads() {
  const std::string json = R"json({
    "slug": "card-bakeoff-tags",
    "kind": "card_bakeoff",
    "kind_label": "Card-Screen Bake-Off",
    "arm": "tags",
    "sheet_id": "sheet-1",
    "title": "Card Screen Bake-Off (tags)",
    "issue": "#468/#469/#470",
    "total": 2,
    "voted": 1,
    "remaining": 1,
    "status": "in_progress",
    "items": [
      {
        "item_id": "slot-a",
        "label": "Pair 1",
        "targets": {"prop": "anchor and shield", "colour": "sapphire"},
        "has_image_a": true,
        "has_image_b": true,
        "vote": {"item_id": "slot-a", "choice": "A", "reviewer": "cross", "note": "crisp"}
      },
      {
        "item_id": "slot-b",
        "label": "Pair 2",
        "targets": {"prop": "split gem", "colour": "gold"},
        "has_image_a": true,
        "has_image_b": true,
        "vote": null
      }
    ]
  })json";
  const auto detail = parse_ballot_detail(json);
  check(detail.items.size() == 2, "two items parsed");
  check(detail.items[0].target_prop == "anchor and shield", "target prop parsed");
  check(detail.items[0].vote.has_value() && detail.items[0].vote->choice == "A", "saved vote parsed");
  check(next_unvoted_index(detail, 0) == 1, "next unvoted skips voted item");

  const auto opts = choice_options_for_kind("card_bakeoff");
  check(opts.size() == 3 && opts[0].value == "A" && opts[2].value == "tie", "card_bakeoff choices");

  const auto tp_opts = choice_options_for_kind("tag_proposals");
  check(tp_opts.size() == 3 && tp_opts[0].value == "accurate", "tag_proposals choices");

  const std::string payload = build_vote_payload(
      detail, detail.items[1], "B", "cross", "better gem", {{"Aprop", "no"}, {"Bprop", "yes"}});
  check(payload.find("\"item_id\":\"slot-b\"") != std::string::npos, "payload has item_id");
  check(payload.find("\"choice\":\"B\"") != std::string::npos, "payload has choice");
  check(payload.find("\"Bprop\":\"yes\"") != std::string::npos, "payload has tags recall");
}

}  // namespace

int main() {
  test_parse_list_and_filter();
  test_detail_navigation_and_payloads();
  std::cout << "ballots_core_tests: " << (g_checks - g_failures) << "/" << g_checks << " passed\n";
  return g_failures == 0 ? 0 : 1;
}
