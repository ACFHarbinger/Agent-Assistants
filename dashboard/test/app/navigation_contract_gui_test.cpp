// The navigation contract: which screens the sidebar offers, under which id, label and group,
// and where every alias and deep-link form lands. A change to the sidebar must keep the ids
// and the landing screens; labels and groups are pinned so that a change to them is a choice
// made in this file, not a side effect.
//
// NAV_CONTRACT_DUMP=1 prints the table in the form kSidebar takes, to paste after such a choice.
#include <QApplication>
#include <QElapsedTimer>
#include <QTreeWidget>

#include <clocale>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <map>
#include <string>
#include <unistd.h>
#include <vector>

#include "app/main_window.hpp"
#include "app/main_window_detail.hpp"
#include "app/server_launcher.hpp"
#include "core/nav_desks.hpp"
#include "core/nav_registry.hpp"
#include "core/settings_store.hpp"
#include "core/url_policy.hpp"
#include "net/api_client.hpp"
#include "screens/ca_tasks/fake_control.hpp"
#include "screens/gallery/gallery_screen.hpp"
#include "support/isolated_settings.hpp"

namespace {

using namespace rp::dashboard;

int g_failures = 0;

void check(bool cond, const std::string& msg) {
  if (cond) {
    std::cout << "ok: " << msg << "\n";
  } else {
    ++g_failures;
    std::cerr << "NAVIGATION CONTRACT FAIL: " << msg << "\n";
  }
}

struct Entry {
  std::string group;
  std::string id;
  std::string label;
};

bool operator==(const Entry& a, const Entry& b) {
  return a.group == b.group && a.id == b.id && a.label == b.label;
}

// The sidebar, top to bottom.
const std::vector<Entry> kSidebar = {
    {"Command & Telemetry", "overview", "Overview"},
    {"Command & Telemetry", "atlas", "Atlas"},
    {"Command & Telemetry", "hints", "Hints"},
    {"Command & Telemetry", "lore_editor", "Lore Editor"},
    {"Command & Telemetry", "daily_sketch", "Daily Sketch"},
    {"Command & Telemetry", "cast", "Cast"},
    {"Command & Telemetry", "figure_lab", "Figure Lab"},
    {"Command & Telemetry", "stats", "Stats"},
    {"Command & Telemetry", "economy", "Economy"},
    {"Command & Telemetry", "bot_arena", "Bot Arena"},
    {"Command & Telemetry", "practice-drills", "Practice Drills"},
    {"Command & Telemetry", "time-log", "Time Log"},
    {"Command & Telemetry", "playtests", "Playtests"},
    {"Command & Telemetry", "bus", "Agent Bus & Questions"},
    {"Command & Telemetry", "telemetry", "Command Telemetry"},
    {"Command & Telemetry", "server", "Server"},
    {"Command & Telemetry", "report", "Report"},
    {"Art Review", "ballots", "Ballot Hub"},
    {"Art Review", "blind", "Blind"},
    {"Art Review", "editor", "Editor"},
    {"Art Review", "review", "Review"},
    {"Art Review", "gallery", "Gallery"},
    {"Art Review", "media", "Media"},
    {"Art Review", "inspect", "Inspect"},
    {"Art Review", "paintover", "Paintover"},
    {"Art Review", "tasks", "Tasks"},
    {"Art Review", "jobs", "Job Queue"},
    {"Creation & Pipeline", "studio", "Art & 3D Studio"},
    {"Creation & Pipeline", "curate", "Curate"},
    {"Creation & Pipeline", "drafts", "Drafts"},
    {"Creation & Pipeline", "presets", "Presets"},
    {"Creation & Pipeline", "training", "Training"},
    {"Creation & Pipeline", "report_card", "Report Card"},
    {"Creation & Pipeline", "provenance", "Provenance"},
    {"Creation & Pipeline", "provenance_join", "Provenance join"},
    {"Creation & Pipeline", "research", "Research"},
    {"Creation & Pipeline", "hpo", "HPO Studies"},
    {"Creation & Pipeline", "bench-review", "Bench Review"},
    {"Creation & Pipeline", "workbench", "Graph Builder"},
    {"Creation & Pipeline", "stage-cursor", "Stage Cursor"},
    {"Dataset & Models", "crawl", "Crawl"},
    {"Dataset & Models", "extract", "Extract"},
    {"Dataset & Models", "stitch", "Stitch"},
    {"Dataset & Models", "stitch-workspace", "Stitch Workspace"},
    {"Dataset & Models", "stitch_lineage", "Stitch Lineage"},
    {"Dataset & Models", "stitch-repair", "Stitch Repair"},
    {"Dataset & Models", "library", "Library"},
    {"Dataset & Models", "search", "Search"},
    {"Dataset & Models", "private_catalog", "References"},
    {"Dataset & Models", "deduplicator", "Deduplicator"},
    {"Dataset & Models", "dataset", "Dataset"},
    {"Dataset & Models", "caption_review", "Caption Review"},
    {"Agents", "ca-home", "Agents Home"},
    {"Agents", "ca-chat", "Chat"},
    {"Agents", "ca-memory", "Memory"},
    {"Agents", "ca-graph", "Graph"},
    {"Agents", "ca-journal", "Journal"},
    {"Agents", "ca-topology", "Orion Topology"},
    {"Agents", "ca-overview", "Agent Overview"},
    {"Agents", "ca-ops", "Operations"},
    {"Agents", "ca-tasks", "Workflow Tasks"},
    {"Agents", "ca-board", "Board"},
    {"Agents", "ca-schedule", "Schedule"},
    {"Agents", "ca-channels", "Channels"},
    {"Agents", "ca-terminals", "Terminals"},
    {"Agents", "ca-settings", "Settings"},
    {"Agents", "ca-orchestrate", "Orchestrate"},
    {"Agents", "whiteboard", "Whiteboard"},
    {"Today", "today", "Today"},
};

std::vector<Entry> sidebar_of(const MainWindow& window) {
  std::vector<Entry> out;
  const QTreeWidget* tree = window.nav_tree();
  for (int i = 0; i < tree->topLevelItemCount(); ++i) {
    const QTreeWidgetItem* group = tree->topLevelItem(i);
    for (int j = 0; j < group->childCount(); ++j) {
      const QTreeWidgetItem* child = group->child(j);
      out.push_back({group->text(0).toStdString(),
                     child->data(0, detail_main_window::kRoleScreenId).toString().toStdString(),
                     child->text(0).toStdString()});
    }
  }
  return out;
}

// A badge ("Tasks (3)") is not part of the label.
std::string without_badge(std::string label) {
  const auto at = label.rfind(" (");
  if (at != std::string::npos && !label.empty() && label.back() == ')') label.erase(at);
  return label;
}

void test_sidebar(const std::vector<Entry>& now) {
  check(now.size() == kSidebar.size(),
        "the sidebar offers " + std::to_string(kSidebar.size()) + " screens (now " +
            std::to_string(now.size()) + ")");
  std::map<std::string, Entry> by_id;
  for (const auto& e : now) by_id[e.id] = e;
  check(by_id.size() == now.size(), "no screen id is in the sidebar twice");
  for (const auto& want : kSidebar) {
    const auto it = by_id.find(want.id);
    if (it == by_id.end()) {
      check(false, "the sidebar still offers '" + want.id + "'");
      continue;
    }
    check(it->second.label == want.label,
          "'" + want.id + "' is labelled '" + want.label + "' (now '" + it->second.label + "')");
    check(it->second.group == want.group,
          "'" + want.id + "' sits under '" + want.group + "' (now '" + it->second.group + "')");
  }
  for (const auto& e : now) {
    bool known = false;
    for (const auto& want : kSidebar) known = known || want.id == e.id;
    check(known, "'" + e.id + "' is in the pinned table");
  }
  check(now == kSidebar, "the sidebar lists the screens in the pinned order");

  // #544: no two entries share a label, whatever their group.
  std::map<std::string, int> uses;
  for (const auto& e : now) ++uses[e.label];
  std::string shared;
  for (const auto& [label, n] : uses) {
    if (n > 1) shared += (shared.empty() ? "" : ", ") + label;
  }
  check(shared.empty(), "no label is used by two entries (shared: [" + shared + "])");
}

// Every form a link to a screen can take lands on that screen.
void test_links(MainWindow& window) {
  struct Link {
    std::string uri;
    std::string lands_on;
  };
  const std::vector<Link> links = {
      {"overview", "overview"},
      {"", "overview"},
      {"home", "overview"},
      {"Home", "overview"},
      {"#/overview", "overview"},
      {"/overview", "overview"},
      {"  #/overview  ", "overview"},
      {"OVERVIEW", "overview"},
      {"queue", "jobs"},
      {"#/queue", "jobs"},
      {"jobs", "jobs"},
      {"agents", "ca-home"},
      {"ca-home", "ca-home"},
      // Gallery and Media are screens of their own; the alias to Review applies only where
      // they are not registered.
      {"gallery", "gallery"},
      {"media", "media"},
      {"#/tasks?id=abc", "tasks"},
      {"#/tasks/extra/path", "tasks"},
      {"presets?role=writer&x", "presets"},
  };
  for (const auto& link : links) {
    const bool went = window.navigate_to(link.uri);
    check(went && window.active_screen_id() == link.lands_on,
          "'" + link.uri + "' opens '" + link.lands_on + "' (now '" + window.active_screen_id() +
              "')");
    check(window.selected_nav_screen_id() == link.lands_on,
          "'" + link.uri + "' selects '" + link.lands_on + "' in the sidebar");
  }

  window.navigate_to("overview");
  check(!window.navigate_to("no-such-screen"), "an unknown screen id is refused");
  check(window.active_screen_id() == "overview", "a refused link leaves the open screen alone");

  window.navigate_to("#/tasks?id=abc&note=a%20b");
  check(window.active_route().screen_id == "tasks" &&
            window.active_route().params.count("id") == 1 &&
            window.active_route().params.at("id") == "abc" &&
            window.active_route().params.at("note") == "a b",
        "a link's parameters reach the route, decoded");
  check(parse_navigation_uri(format_navigation_uri(window.active_route())).params ==
            window.active_route().params,
        "a route written back as a link reads the same");
}

// The filter narrows the sidebar and gives everything back.
void test_filter(MainWindow& window) {
  const int all = window.visible_nav_item_count();
  window.set_nav_filter("job queue");
  QApplication::processEvents();
  check(window.visible_nav_item_count() >= 1 && window.visible_nav_item_count() < all,
        "the filter narrows the sidebar");
  check(!window.nav_item_text("jobs").isEmpty(), "the filter finds a screen by its label");
  window.set_nav_filter("");
  QApplication::processEvents();
  check(window.visible_nav_item_count() == all, "an empty filter shows every screen again");
}

template <typename Predicate>
bool until(Predicate done) {
  QElapsedTimer clock;
  clock.start();
  while (!done() && clock.elapsed() < 5000)
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
  return done();
}

// F5 / Ctrl+R must re-activate with the current route, so Gallery dir= and
// Tasks open= survive refresh.
void test_refresh_keeps_route_params(MainWindow& window, ApiClient& api) {
  rp::dashboard::test::FakeControl control;
  const std::string url = "http://127.0.0.1:" + std::to_string(control.port());
  std::string err;
  check(api.set_base_url(url, &err), "the contract client retargets to a fake control");
  control.reply("GET /gallery?dir=pack_01", 200,
                R"({"path":"pack_01","dirs":["sub"],"images":[{"name":"img_2.png"}],"truncated":false})");
  control.reply("GET /gallery", 200,
                R"({"path":"","dirs":["pack_01"],"images":[],"truncated":false})");
  check(window.navigate_to("#/gallery?dir=pack_01"), "gallery dir= opens");
  auto* gallery = dynamic_cast<gallery::GalleryScreen*>(window.screen_by_id("gallery"));
  check(gallery != nullptr && gallery->gallery_widget() != nullptr, "gallery screen is live");
  if (gallery == nullptr || gallery->gallery_widget() == nullptr) return;
  check(until([&] { return gallery->gallery_widget()->browser().current_path() == "pack_01"; }),
        "gallery lists the dir= folder");
  check(window.active_route().params.count("dir") == 1 &&
            window.active_route().params.at("dir") == "pack_01",
        "the gallery route keeps dir=");
  window.refresh_active_screen();
  check(until([&] { return control.count("GET", "/gallery?dir=pack_01") >= 2; }),
        "F5 reloads the gallery folder named in the route");
  check(gallery->gallery_widget()->browser().current_path() == "pack_01",
        "F5 keeps the gallery dir= folder on screen");
  check(control.count("GET", "/gallery") == 0, "F5 does not drop dir= and list the pack root");
  check(window.active_route().params.count("dir") == 1 &&
            window.active_route().params.at("dir") == "pack_01",
        "F5 leaves the gallery route params in place");

  check(window.navigate_to("#/tasks?open=0123456789abcdef0123456789abcdef"),
        "tasks open= opens");
  check(window.active_route().screen_id == "tasks" &&
            window.active_route().params.count("open") == 1 &&
            window.active_route().params.at("open") == "0123456789abcdef0123456789abcdef",
        "the tasks route keeps open=");
  window.refresh_active_screen();
  QApplication::processEvents();
  check(window.active_route().params.count("open") == 1 &&
            window.active_route().params.at("open") == "0123456789abcdef0123456789abcdef",
        "F5 leaves the tasks open= param on the route");
}

// Every screen the window has is on a desk or pinned on top of them, and a desk names only
// screens the window has. A new screen fails here until it is given a desk.
// Today is the SM-INTEGRATE exception: All Screens only, not a desk.
void test_desks(const std::vector<Entry>& now) {
  std::map<std::string, int> places;
  for (const Entry& e : now) places[e.id] = 0;
  auto place = [&](const std::string& id, const std::string& where) {
    check(places.count(id) == 1, where + " names a screen the window has: " + id);
    if (places.count(id)) ++places[id];
  };
  for (const std::string& id : pinned_screens()) place(id, "the pinned list");
  for (const NavDesk& desk : nav_desks()) {
    for (const std::string& id : desk.screens) place(id, desk.label);
  }
  for (const auto& [id, count] : places) {
    if (id == "today") {
      check(count == 0, "today stays off every desk");
      continue;
    }
    check(count >= 1, id + " is pinned or on a desk");
  }
}

}  // namespace

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  std::setlocale(LC_NUMERIC, "C");

  const auto root = std::filesystem::temp_directory_path() /
                    ("ca-nav-contract-" + std::to_string(::getpid()));
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
  std::filesystem::create_directories(root, ec);
  int rc = 0;
  {
    SettingsStore settings(SettingsStore::default_path(root));
    ApiClient api(root);
    ServerLauncher launcher(root, "127.0.0.1", 18879);
    MainWindow window(&api, &settings, &launcher, root.string(), root.string());
    QApplication::processEvents();

    std::vector<Entry> now = sidebar_of(window);
    for (auto& e : now) e.label = without_badge(e.label);

    if (std::getenv("NAV_CONTRACT_DUMP")) {
      for (const auto& e : now) {
        std::cout << "    {\"" << e.group << "\", \"" << e.id << "\", \"" << e.label << "\"},\n";
      }
    } else {
      test_sidebar(now);
      test_desks(now);
      test_links(window);
      test_filter(window);
      test_refresh_keeps_route_params(window, api);
      rc = g_failures == 0 ? 0 : 1;
      std::cout << (rc == 0 ? "navigation contract: PASS" : "navigation contract: FAIL") << "\n";
    }
  }
  std::filesystem::remove_all(root, ec);
  return rc;
}
