#include <iostream>
#include <string>

#include "screens/review/spaced_review.hpp"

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

}  // namespace

int main() {
  using namespace rp::dashboard::review;
  std::string error;

  const std::string queue_json =
      R"({"items":[{"lane":"recall","id":"11111111-1111-1111-1111-111111111111",)"
      R"("note_id":"22222222-2222-2222-2222-222222222222","title":"Attention",)"
      R"("front":"Attention","back":"a weighted sum","anchor_slug":"def","due":10.0,)"
      R"("card_state":"new","leech":false,"target_id":null,"target_title":null,"reason":""},)"
      R"({"lane":"resurface","id":"33333333-3333-3333-3333-333333333333",)"
      R"("note_id":"33333333-3333-3333-3333-333333333333","title":"Old","front":"",)"
      R"("back":"","anchor_slug":"","due":1.0,"card_state":null,"leech":false,)"
      R"("target_id":null,"target_title":null,"reason":""}],"strict":{"due_recall":1,)"
      R"("due_resurface":1,"due_unblock":0,"overdue":0,"reviewed_today":0,"daily_target":20}})";
  SpacedQueue queue;
  check(parse_spaced_queue(queue_json, queue, &error), "queue parses: " + error);
  check(queue.items.size() == 2, "two items");
  check(count_lane(queue, "recall") == 1 && count_lane(queue, "resurface") == 1, "lanes");
  check(queue.strict && queue.strict->due_recall == 1 && queue.strict->daily_target == 20,
        "strict");
  check(spaced_lane_label("recall") == "Recall", "label");

  SpacedCard card;
  check(parse_spaced_card(
            R"({"card":{"id":"11111111-1111-1111-1111-111111111111","note_id":"n",)"
            R"("front":"Q","back":"A","state":"review","due":3,"reps":1,"lapses":0,)"
            R"("suspended":false,"leech":false},"became_leech":false})",
            card, &error) &&
            card.state == "review" && card.reps == 1,
        "graded card");

  SpacedSettings settings;
  check(parse_spaced_settings(
            R"({"desired_retention":0.9,"new_per_day":5,"reviews_per_day":200,)"
            R"("leech_lapses":8,"strict":true})",
            settings, &error) &&
            settings.new_per_day == 5 && settings.strict,
        "settings");

  check(spaced_queue_path(1.0, "recall", "lane").find("/ca/review/queue?now=") == 0, "path");
  check(spaced_create_card_body("note", 1.0).find("\"note_id\":\"note\"") != std::string::npos,
        "create");
  check(spaced_grade_body(3, 1.0).find("\"rating\":3") != std::string::npos, "grade");
  check(spaced_bury_body("recall", "abc", 1.0).find("\"lane\":\"recall\"") != std::string::npos,
        "bury");
  check(!parse_spaced_queue("[]", queue), "array is not a queue");

  if (g_failures) {
    std::cerr << g_failures << " of " << g_checks << " checks failed\n";
    return 1;
  }
  std::cout << g_checks << " checks passed\n";
  return 0;
}
