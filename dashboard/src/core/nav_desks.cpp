#include "core/nav_desks.hpp"

#include <algorithm>

namespace rp::dashboard {

namespace {

bool lists(const std::vector<std::string>& ids, std::string_view id) {
  return std::find(ids.begin(), ids.end(), id) != ids.end();
}

const NavDesk* find_desk(std::string_view id) {
  for (const NavDesk& desk : nav_desks()) {
    if (desk.id == id) return &desk;
  }
  return nullptr;
}

}  // namespace

const std::vector<NavDesk>& nav_desks() {
  static const std::vector<NavDesk> kDesks = {
      {"review", "Art Desk", {"review", "ballots", "blind", "inspect", "paintover", "gallery", "media", "editor", "jobs"}},
      {"create",
       "Studio Desk",
       {"studio", "figure_lab", "cast", "curate", "drafts", "presets", "library", "provenance",
        "provenance_join", "stage-cursor", "jobs"}},
      {"collect",
       "Source Desk",
       {"crawl", "search", "private_catalog", "extract", "stitch", "stitch-workspace",
        "stitch_lineage", "stitch-repair", "deduplicator"}},
      {"train",
       "Training Desk",
       {"dataset", "caption_review", "training", "report_card", "hpo", "bench-review", "research", "workbench"}},
      {"game", "Game Desk", {"atlas", "cast", "stats", "economy", "bot_arena", "practice-drills",
                             "time-log", "hints", "lore_editor", "daily_sketch", "playtests", "report"}},
      {"crew",
       "Agent Desk",
       {"ca-home", "ca-chat", "ca-board", "ca-tasks", "ca-schedule", "ca-channels", "ca-terminals",
        "ca-orchestrate", "whiteboard", "ca-memory", "ca-graph", "ca-journal", "ca-topology", "ca-overview",
        "ca-ops", "telemetry", "server", "ca-settings"}},
  };
  return kDesks;
}

const std::vector<std::string>& pinned_screens() {
  static const std::vector<std::string> kPinned = {"overview", "tasks", "bus"};
  return kPinned;
}

bool is_desk_id(std::string_view id) { return id == kAllDesk || find_desk(id) != nullptr; }

std::vector<std::string> desk_choices() {
  std::vector<std::string> out;
  for (const NavDesk& desk : nav_desks()) out.push_back(desk.id);
  out.emplace_back(kAllDesk);
  return out;
}

std::string desk_label(std::string_view id) {
  const NavDesk* desk = find_desk(id);
  return desk ? desk->label : std::string("All Screens");
}

std::vector<std::string> desk_screens(std::string_view desk_id, const std::vector<std::string>& known) {
  std::vector<std::string> out;
  const NavDesk* desk = find_desk(desk_id);
  if (!desk) return out;
  for (const auto* part : {&pinned_screens(), &desk->screens}) {
    for (const std::string& id : *part) {
      if (lists(known, id)) out.push_back(id);
    }
  }
  return out;
}

std::string desk_after_opening(std::string_view open, std::string_view screen) {
  const NavDesk* showing = find_desk(open);
  if (!showing) return kAllDesk;
  if (lists(pinned_screens(), screen) || lists(showing->screens, screen)) return showing->id;
  for (const NavDesk& desk : nav_desks()) {
    if (lists(desk.screens, screen)) return desk.id;
  }
  return kAllDesk;
}

}  // namespace rp::dashboard
