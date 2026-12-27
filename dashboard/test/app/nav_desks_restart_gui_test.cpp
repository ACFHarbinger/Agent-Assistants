// The sidebar's desk across a restart: the saved desk is kept when the screen that reopens is
// not on it, the choice is read back from the settings file, a screen asked for at launch is a
// jump like any other, and the groups folded on All Screens survive a desk, a search and a close.
#include <QApplication>
#include <QComboBox>
#include <QTreeWidget>

#include <clocale>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>
#include <unistd.h>

#include "app/main_window.hpp"
#include "app/main_window_detail.hpp"
#include "app/server_launcher.hpp"
#include "core/settings_store.hpp"
#include "net/api_client.hpp"
#include "support/isolated_settings.hpp"

namespace {

using namespace rp::dashboard;
namespace fs = std::filesystem;

int g_checks = 0;
int g_failures = 0;

void check(bool cond, const std::string& msg) {
  ++g_checks;
  if (!cond) {
    ++g_failures;
    std::cerr << "FAIL: " << msg << "\n";
  }
}

// One start of the program on a data root: its own settings object, read from the file.
struct Run {
  explicit Run(const fs::path& root, std::optional<NavigationRequest> at = std::nullopt)
      : settings(SettingsStore::default_path(root)), api(root), launcher(root, "127.0.0.1", 18879) {
    settings.load();
    before = settings.value("ui.nav_desk");
    window = std::make_unique<MainWindow>(&api, &settings, &launcher, root.string(), root.string(), at);
    window->show();
    QApplication::processEvents();
  }
  // The window is closed as a person closes it, which is what saves the session.
  ~Run() {
    window->close();
    QApplication::processEvents();
  }
  std::string where() const { return window->nav_desk() + ", at " + window->active_screen_id(); }

  SettingsStore settings;
  ApiClient api;
  ServerLauncher launcher;
  std::string before;  // the desk the file held before this window was built
  std::unique_ptr<MainWindow> window;
};

fs::path fresh_root(const char* name) {
  const fs::path root = fs::temp_directory_path() / ("ca-desks-restart-" + std::to_string(::getpid())) / name;
  std::error_code ec;
  fs::remove_all(root, ec);
  fs::create_directories(root, ec);
  return root;
}

void test_the_saved_desk_survives(const fs::path& root) {
  {
    Run first(root);
    first.window->navigate_to("stats");
    first.window->set_nav_desk("crew");
    QApplication::processEvents();
    check(first.window->active_screen_id() == "stats" && first.window->selected_nav_screen_id().empty(),
          "choosing a desk that does not list the open screen leaves it open, with no row selected");
  }
  {
    Run second(root);
    check(second.before == "crew", "the choice was in the settings file (" + second.before + ")");
    check(second.window->active_screen_id() == "stats", "the next window reopens the screen that was open");
    check(second.window->nav_desk() == "crew" && second.window->nav_desk_box()->currentText() == "Agent Desk",
          "on the saved desk, though that desk does not list it (" + second.where() + ")");
    check(second.settings.value("ui.nav_desk") == "crew", "and the saved choice is untouched");
    check(second.window->selected_nav_screen_id().empty(), "no row is selected, as when the window closed");
    check(second.window->navigate_to("economy") && second.window->nav_desk() == "game",
          "a jump the person makes afterwards still opens the screen's desk");
  }
}

// Reopening the last screen is off and a start screen is set: that is no jump either.
void test_a_start_screen_keeps_the_desk(const fs::path& root) {
  {
    SettingsStore settings(SettingsStore::default_path(root));
    settings.load();
    settings.set_bool("ui.restore_last_screen", false);
    settings.set_string("ui.startup_screen", "review");
    settings.set_string("ui.nav_desk", "crew");
    settings.save();
  }
  Run run(root);
  check(run.window->active_screen_id() == "review", "the window starts on the start screen");
  check(run.window->nav_desk() == "crew" && run.settings.value("ui.nav_desk") == "crew",
        "and keeps the saved desk (" + run.where() + ")");
}

// A screen asked for when the program is launched is the person's jump.
void test_a_screen_asked_for_at_launch_is_a_jump(const fs::path& root) {
  {
    SettingsStore settings(SettingsStore::default_path(root));
    settings.load();
    settings.set_string("ui.nav_desk", "crew");
    settings.save();
  }
  Run run(root, NavigationRequest{"stats", {}});
  check(run.window->active_screen_id() == "stats" && run.window->nav_desk() == "game",
        "a screen asked for at launch opens its desk (" + run.where() + ")");
  check(run.window->selected_nav_screen_id() == "stats", "and is selected there");
}

// The last group of the sidebar that has screens under it, or null on a desk's list.
QTreeWidgetItem* last_group(const MainWindow& window) {
  const QTreeWidget* tree = window.nav_tree();
  for (int i = tree->topLevelItemCount() - 1; i >= 0; --i) {
    if (tree->topLevelItem(i)->childCount() > 0) return tree->topLevelItem(i);
  }
  return nullptr;
}

// The first group that does not hold the open screen (a group is opened to show its selection).
QTreeWidgetItem* first_other_group(const MainWindow& window) {
  const QTreeWidget* tree = window.nav_tree();
  for (int i = 0; i < tree->topLevelItemCount(); ++i) {
    QTreeWidgetItem* group = tree->topLevelItem(i);
    bool holds_open = false;
    for (int j = 0; j < group->childCount(); ++j) holds_open = holds_open || group->child(j)->isSelected();
    if (group->childCount() > 0 && !holds_open && group != last_group(window)) return group;
  }
  return nullptr;
}

int folded_groups(const MainWindow& window) {
  int folded = 0;
  const QTreeWidget* tree = window.nav_tree();
  for (int i = 0; i < tree->topLevelItemCount(); ++i) {
    if (tree->topLevelItem(i)->childCount() > 0 && !tree->topLevelItem(i)->isExpanded()) ++folded;
  }
  return folded;
}

void test_folded_groups_are_kept(const fs::path& root) {
  std::string name;
  {
    Run first(root);
    first.window->navigate_to("overview");  // not in the last group
    QTreeWidgetItem* group = last_group(*first.window);
    if (group == nullptr) return check(false, "All Screens has groups");
    name = group->text(0).toStdString();
    group->setExpanded(false);
    check(folded_groups(*first.window) == 1, "one group is folded: " + name);

    first.window->set_nav_desk("review");
    check(last_group(*first.window) == nullptr, "a desk's list has no groups");
    first.window->set_nav_desk("all");
    group = last_group(*first.window);
    check(group && group->text(0).toStdString() == name && !group->isExpanded() && folded_groups(*first.window) == 1,
          "back on All Screens the group is still folded, and no other is");

    first.window->set_nav_filter("stats");
    check(folded_groups(*first.window) == 0, "what a search finds is shown unfolded");
    first.window->set_nav_filter("");
    group = last_group(*first.window);
    check(group && !group->isExpanded() && folded_groups(*first.window) == 1,
          "and after the search it is folded still");

    first.window->set_nav_desk("review");  // closed with a desk open
  }
  std::string other;
  {
    Run second(root);
    check(second.window->nav_desk() == "review", "the next window opens on the desk (" + second.where() + ")");
    second.window->set_nav_desk("all");
    QTreeWidgetItem* group = last_group(*second.window);
    check(group && group->text(0).toStdString() == name && !group->isExpanded(),
          "the group folded before the desk was opened is folded in the next window");
    check(folded_groups(*second.window) == 1, "and a desk's rows were not saved as folded groups (" +
                                                  std::to_string(folded_groups(*second.window)) + " folded)");

    // Closed on All Screens: what is folded then is what is saved, not what was remembered.
    QTreeWidgetItem* first = first_other_group(*second.window);
    if (group == nullptr || first == nullptr) return check(false, "All Screens has a second group to fold");
    other = first->text(0).toStdString();
    group->setExpanded(true);
    first->setExpanded(false);
  }
  Run third(root);
  check(third.window->nav_desk() == "all", "the third window opens on All Screens (" + third.where() + ")");
  int folded_other = 0;
  for (int i = 0; i < third.window->nav_tree()->topLevelItemCount(); ++i) {
    const QTreeWidgetItem* group = third.window->nav_tree()->topLevelItem(i);
    if (!group->isExpanded() && group->text(0).toStdString() == other) ++folded_other;
  }
  check(folded_other == 1 && folded_groups(*third.window) == 1,
        "a window closed on All Screens opens with the group folded then, and only that: " + other + " (" +
            std::to_string(folded_groups(*third.window)) + " folded)");
}

}  // namespace

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  std::setlocale(LC_NUMERIC, "C");

  test_the_saved_desk_survives(fresh_root("survives"));
  test_a_start_screen_keeps_the_desk(fresh_root("start"));
  test_a_screen_asked_for_at_launch_is_a_jump(fresh_root("asked"));
  test_folded_groups_are_kept(fresh_root("folded"));

  std::error_code ec;
  fs::remove_all(fs::temp_directory_path() / ("ca-desks-restart-" + std::to_string(::getpid())), ec);
  std::cout << "nav_desks_restart_gui_test: " << (g_checks - g_failures) << "/" << g_checks << " passed\n";
  return g_failures == 0 ? 0 : 1;
}
