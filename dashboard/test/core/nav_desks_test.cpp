// The sidebar's desks (core/nav_desks.hpp): which screens each lists, and which desk shows
// after a screen is opened from another.
#include <algorithm>
#include <iostream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "core/nav_desks.hpp"

using namespace rp::dashboard;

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

using Ids = std::vector<std::string>;

std::string joined(const Ids& ids) {
  std::string out;
  for (const auto& id : ids) out += (out.empty() ? "" : " ") + id;
  return out;
}

void test_table() {
  const std::vector<std::pair<std::string, Ids>> want = {
      {"review", {"review", "ballots", "blind", "inspect", "paintover", "gallery", "media", "editor", "jobs"}},
      {"create", {"studio", "figure_lab", "cast", "curate", "drafts", "presets", "library", "provenance",
                  "provenance_join", "stage-cursor", "jobs"}},
      {"collect", {"crawl", "search", "private_catalog", "extract", "stitch", "stitch-workspace",
                   "stitch_lineage", "stitch-repair", "deduplicator"}},
      {"train", {"dataset", "caption_review", "training", "report_card", "hpo", "bench-review", "research", "workbench"}},
      {"game", {"atlas", "cast", "stats", "economy", "bot_arena", "practice-drills",
                "time-log", "hints", "lore_editor", "daily_sketch", "playtests", "report"}},
      {"crew",
       {"ca-home", "ca-chat", "ca-board", "ca-tasks", "ca-schedule", "ca-channels", "ca-terminals", "ca-orchestrate",
        "whiteboard", "ca-memory", "ca-graph", "ca-journal", "ca-topology", "ca-overview", "ca-ops", "telemetry",
        "server", "ca-settings"}},
  };
  // The name says what the desk holds; the id is what a person's settings keep, and stays.
  const char* const labels[] = {"Art Desk",      "Studio Desk", "Source Desk",
                                "Training Desk", "Game Desk",   "Agent Desk"};
  const auto& desks = nav_desks();
  check(desks.size() == want.size(), "six desks");
  for (size_t i = 0; i < std::min(desks.size(), want.size()); ++i) {
    check(desks[i].id == want[i].first, "desk " + std::to_string(i + 1) + " is " + want[i].first);
    check(desks[i].screens == want[i].second, want[i].first + " lists " + joined(want[i].second));
    const std::string label = i < std::size(labels) ? labels[i] : "";
    check(desks[i].label == label && desk_label(desks[i].id) == label, "it is called " + label);
  }
  check(pinned_screens() == Ids({"overview", "tasks", "bus"}), "Overview, Tasks and the bus are on every desk");
  check(desk_label("all") == "All Screens" && desk_label("nonsense") == "All Screens", "the rest is All Screens");

  // Job Queue and Cast are on two desks on purpose; nothing else is, and a pinned screen is
  // on none, or it would be listed twice.
  std::map<std::string, int> seen;
  for (const auto& desk : desks) {
    Ids once = desk.screens;
    std::sort(once.begin(), once.end());
    check(std::adjacent_find(once.begin(), once.end()) == once.end(), desk.id + " lists no screen twice");
    for (const auto& id : desk.screens) ++seen[id];
  }
  for (const auto& [id, count] : seen) {
    const bool twice = id == "jobs" || id == "cast";
    check(count == (twice ? 2 : 1), id + " is on " + (twice ? "two desks" : "one desk"));
  }
  for (const auto& id : pinned_screens()) check(seen.count(id) == 0, id + " is pinned, so on no desk's own list");
  check(seen.size() == 65, "65 screens beside the three pinned ones (" + std::to_string(seen.size()) + ")");

  check(is_desk_id("review") && is_desk_id("crew") && is_desk_id("all"), "the six ids and \"all\" are desks");
  check(!is_desk_id("") && !is_desk_id("Review") && !is_desk_id("review ") && !is_desk_id("jobs"),
        "nothing else is");
  check(desk_choices() == Ids({"review", "create", "collect", "train", "game", "crew", "all"}),
        "a selector offers the six desks in working order, then All Screens");
}

void test_desk_screens() {
  Ids known = {"overview", "tasks",  "bus",    "review", "blind", "inspect",
               "gallery",  "media", "editor", "jobs",   "atlas"};
  check(desk_screens("review", known) ==
            Ids({"overview", "tasks", "bus", "review", "blind", "inspect", "gallery", "media", "editor", "jobs"}),
        "a desk lists the pinned screens, then its own, in its order");
  known.erase(std::find(known.begin(), known.end(), "gallery"));
  known.erase(std::find(known.begin(), known.end(), "tasks"));
  check(desk_screens("review", known) ==
            Ids({"overview", "bus", "review", "blind", "inspect", "media", "editor", "jobs"}),
        "a screen this build does not have is left out, pinned or not");
  check(desk_screens("game", known) == Ids({"overview", "bus", "atlas"}), "and so for another desk");
  check(desk_screens("all", known).empty() && desk_screens("nonsense", known).empty() &&
            desk_screens("", known).empty(),
        "\"all\" and an unknown desk list nothing of their own");
  check(desk_screens("review", {}).empty(), "with no screens there is nothing to list");
}

void test_after_opening() {
  check(desk_after_opening("review", "blind") == "review", "a screen of the open desk keeps it");
  check(desk_after_opening("review", "tasks") == "review" && desk_after_opening("game", "overview") == "game" &&
            desk_after_opening("train", "bus") == "train",
        "a pinned screen keeps it");
  check(desk_after_opening("review", "atlas") == "game", "a screen of another desk opens that desk");
  check(desk_after_opening("game", "ca-chat") == "crew" && desk_after_opening("crew", "crawl") == "collect",
        "whichever it is");
  // On two desks: the open one when it is one of them, else the first that lists it.
  check(desk_after_opening("create", "jobs") == "create" && desk_after_opening("review", "jobs") == "review",
        "Job Queue stays on the open desk when that lists it");
  check(desk_after_opening("game", "jobs") == "review" && desk_after_opening("crew", "cast") == "create",
        "from elsewhere it opens the first desk that lists it");
  check(desk_after_opening("game", "cast") == "game" && desk_after_opening("create", "cast") == "create",
        "Cast stays on Game and on Create");
  check(desk_after_opening("all", "atlas") == "all" && desk_after_opening("all", "nonsense") == "all",
        "All Screens stays, whatever opens");
  check(desk_after_opening("review", "nonsense") == "all" && desk_after_opening("review", "") == "all",
        "a screen on no desk shows All Screens, where it is listed");
  check(desk_after_opening("nonsense", "atlas") == "all" && desk_after_opening("", "atlas") == "all",
        "an unknown desk is All Screens");
}

}  // namespace

int main() {
  test_table();
  test_desk_screens();
  test_after_opening();
  std::cout << "nav_desks_tests: " << (g_checks - g_failures) << "/" << g_checks << " passed\n";
  return g_failures == 0 ? 0 : 1;
}
