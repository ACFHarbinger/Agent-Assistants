#include <cassert>
#include <iostream>
#include <string>

#include "atlas_timeline_fixture.hpp"
#include "screens/atlas/shell/atlas_timeline_model.hpp"

using namespace rp::dashboard::atlas_shell;

int main() {
  LoreTimeline timeline;
  std::string error;
  assert(parse_lore_timeline_json(kTimelineReply, timeline, &error));
  assert(timeline.events.size() == 4);
  assert(timeline.events[0].group == TimelineGroup::kSpine && timeline.events[0].number == 1);
  assert(timeline.events[1].number == 2 && timeline.events[1].line == 11);
  assert(timeline.events[0].text == "The Flood. The river takes the lower town.");
  assert(timeline.events[2].group == TimelineGroup::kRelative && timeline.events[2].number == 0);
  assert(timeline.events[2].placements.size() == 1 && timeline.events[2].placements[0] == "before The Flood");
  assert(timeline.events[3].group == TimelineGroup::kUnplaced && timeline.events[3].placements.empty());

  assert(filter_timeline(timeline, "").size() == 4);
  assert(filter_timeline(timeline, "MARA").size() == 1);
  assert(filter_timeline(timeline, "walls").size() == 1);
  assert(filter_timeline(timeline, "nothing here").empty());

  // A broken reply leaves the last good timeline in place.
  assert(!parse_lore_timeline_json(R"({"spine": []})", timeline, &error));
  assert(!error.empty() && timeline.events.size() == 4);
  assert(!parse_lore_timeline_json("not json", timeline, &error));
  assert(format_timeline_fetch_error(500, "", R"({"error": "bible unreadable"})").find("bible unreadable") !=
         std::string::npos);
  std::cout << "atlas_timeline_core_tests: PASS\n";
  return 0;
}
