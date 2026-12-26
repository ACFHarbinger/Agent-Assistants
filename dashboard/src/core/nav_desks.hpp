// The sidebar's desks: the screens one kind of work needs, in working order.
//
//   review   Review, Blind, Inspect, Gallery, Media, Editor, Job Queue
//   create   Art & 3D Studio, Figure Lab, Cast, Curate, Drafts, Presets, Library, Provenance,
//            Job Queue
//   collect  Crawl, Search, References, Extract, Stitch, Stitch Workspace, Deduplicator
//   train    Dataset, Caption Review, Training, HPO Studies, Bench Review, Research, Graph Builder
//   game     Atlas, Cast, Stats, Economy, Playtests, Report
//   crew     the agents' screens, Command Telemetry and Server
//
// Overview, Tasks and Agent Bus & Questions sit on top of every desk. A desk filters the
// sidebar and removes no screen: "all" is the sidebar with every screen under its group, and
// the filter box, the command palette and next/previous screen reach every screen from any
// desk. Job Queue and Cast are on two desks on purpose. Qt-free.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace rp::dashboard {

struct NavDesk {
  std::string id;                    // "review": what ui.nav_desk stores
  std::string label;                 // "Review Desk"
  std::vector<std::string> screens;  // screen ids top to bottom, without the pinned ones
};

inline constexpr const char* kAllDesk = "all";

// The six desks, in working order.
const std::vector<NavDesk>& nav_desks();

// The screens on top of every desk, top to bottom.
const std::vector<std::string>& pinned_screens();

// One of the six ids, or "all".
bool is_desk_id(std::string_view id);

// What a desk selector offers, top to bottom: the six desks, then "all".
std::vector<std::string> desk_choices();

// "Review Desk"; "All Screens" for "all" and for an id that is not a desk.
std::string desk_label(std::string_view id);

// What a desk lists, top to bottom: the pinned screens, then its own, leaving out any id that
// is not in `known` (a screen this build does not have). Empty for "all" and for an id that is
// not a desk: the caller then lists every screen.
std::vector<std::string> desk_screens(std::string_view desk, const std::vector<std::string>& known);

// The desk to show once `screen` is open and `open` was showing. `open` stays when it lists
// the screen, when the screen is pinned, and when `open` is "all"; otherwise it is the first
// desk that lists the screen, or "all" when none does.
std::string desk_after_opening(std::string_view open, std::string_view screen);

}  // namespace rp::dashboard
