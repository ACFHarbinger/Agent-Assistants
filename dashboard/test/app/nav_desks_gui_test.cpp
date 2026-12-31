// The sidebar's desks in the window: what the selector offers, what a desk lists, that Tasks
// and the bus keep their badges in it, where a jump lands, that the filter and next/previous
// screen still reach every screen, and that the choice is saved and follows the setting.
#include <QAccessible>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStyle>
#include <QStyleOptionComboBox>
#include <QTreeWidget>

#include <algorithm>
#include <clocale>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iostream>
#include <string>
#include <unistd.h>
#include <vector>

#include "app/command_palette_dialog.hpp"
#include "app/main_window.hpp"
#include "app/main_window_detail.hpp"
#include "app/server_launcher.hpp"
#include "core/nav_desks.hpp"
#include "core/settings_store.hpp"
#include "core/theme.hpp"
#include "net/api_client.hpp"
#include "support/isolated_settings.hpp"

namespace {

using namespace rp::dashboard;
using Ids = std::vector<std::string>;

int g_checks = 0;
int g_failures = 0;

void check(bool cond, const std::string& msg) {
  ++g_checks;
  if (!cond) {
    ++g_failures;
    std::cerr << "FAIL: " << msg << "\n";
  }
}

std::string id_of(const QTreeWidgetItem* item) {
  return item ? item->data(0, detail_main_window::kRoleScreenId).toString().toStdString() : std::string();
}

Ids listed(const MainWindow& window) {
  Ids out;
  for (const QTreeWidgetItem* item : window.nav_screen_items()) out.push_back(id_of(item));
  return out;
}

std::string joined(const Ids& ids) {
  std::string out;
  for (const auto& id : ids) out += (out.empty() ? "" : " ") + id;
  return out;
}

Ids with_pinned(Ids own) {
  Ids out = pinned_screens();
  out.insert(out.end(), own.begin(), own.end());
  return out;
}

const NavDesk& desk(const std::string& id) {
  for (const NavDesk& d : nav_desks()) {
    if (d.id == id) return d;
  }
  std::cerr << "no desk " << id << "\n";
  std::exit(2);
}

// The line under the pinned screens, or null.
QTreeWidgetItem* rule_of(const MainWindow& window) {
  const QTreeWidget* tree = window.nav_tree();
  for (int i = 0; i < tree->topLevelItemCount(); ++i) {
    QTreeWidgetItem* item = tree->topLevelItem(i);
    if (QWidget* w = tree->itemWidget(item, 0); w && w->objectName() == "navDeskRule") return item;
  }
  return nullptr;
}

// The line covers its own row and no part of the screen under it.
bool rule_keeps_to_its_row(const MainWindow& window) {
  QTreeWidgetItem* rule = rule_of(window);
  if (rule == nullptr) return false;
  const QTreeWidget* tree = window.nav_tree();
  const QRect line = tree->itemWidget(rule, 0)->geometry();
  return line.height() == tree->visualItemRect(rule).height() &&
         !line.intersects(tree->visualItemRect(tree->itemBelow(rule)));
}

// The first name the selector has no room for, or nothing.
std::string cut_desk_name(MainWindow& window) {
  const QComboBox* box = window.nav_desk_box();
  QStyleOptionComboBox option;
  option.initFrom(box);
  option.editable = false;
  const int room = box->style()->subControlRect(QStyle::CC_ComboBox, &option, QStyle::SC_ComboBoxEditField, box).width();
  for (int i = 0; i < box->count(); ++i) {
    const int needs = box->fontMetrics().horizontalAdvance(box->itemText(i));
    if (needs > room) {
      return box->itemText(i).toStdString() + " needs " + std::to_string(needs) + " of " + std::to_string(room);
    }
  }
  return {};
}

bool run_command(MainWindow& window, const std::string& id) {
  std::vector<std::function<void()>> actions;
  for (const auto& entry : window.collect_palette_entries(&actions)) {
    if (entry.id != id) continue;
    actions.at(entry.action_index)();
    QApplication::processEvents();
    return true;
  }
  return false;
}

// What a screen reader was asked to say, in order.
std::vector<std::string> g_said;

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
void hear(QAccessibleEvent* event) {
  if (event->type() != QAccessible::Announcement) return;
  g_said.push_back(static_cast<QAccessibleAnnouncementEvent*>(event)->message().toStdString());
}

std::vector<std::string> said(const std::string& line) { return {line}; }
#else
void hear(QAccessibleEvent*) {}

// Qt before 6.8 cannot announce: only the status line says it there.
std::vector<std::string> said(const std::string&) { return {}; }
#endif

QLabel* status_label(const MainWindow& window) {
  for (QLabel* label : window.findChildren<QLabel*>()) {
    if (label->accessibleName() == "Status message") return label;
  }
  return nullptr;
}

std::string status_line(const MainWindow& window) {
  const QLabel* label = status_label(window);
  return label ? label->text().toStdString() : "(no status line)";
}

const int kMark = Qt::UserRole + 900;  // on a row, to see whether the sidebar was built again

void press(QWidget* widget, int key) {
  QKeyEvent down(QEvent::KeyPress, key, Qt::NoModifier);
  QApplication::sendEvent(widget, &down);
  QKeyEvent up(QEvent::KeyRelease, key, Qt::NoModifier);
  QApplication::sendEvent(widget, &up);
  QApplication::processEvents();
}

void test_selector(MainWindow& window, int every) {
  QComboBox* box = window.nav_desk_box();
  check(window.nav_desk() == "all", "a new window shows every screen");
  check(box && box->count() == 7, "the selector offers six desks and All Screens");
  if (!box) return;
  const char* labels[] = {"Art Desk", "Studio Desk", "Source Desk", "Training Desk",
                          "Game Desk",   "Agent Desk",   "All Screens"};
  const char* ids[] = {"review", "create", "collect", "train", "game", "crew", "all"};
  for (int i = 0; i < 7 && i < box->count(); ++i) {
    check(box->itemText(i) == labels[i] && box->itemData(i).toString() == ids[i],
          std::string("choice ") + std::to_string(i + 1) + " is " + labels[i]);
  }
  check(box->currentData().toString() == "all", "it shows All Screens");
  check(!box->accessibleName().isEmpty() && !box->toolTip().isEmpty(), "it has a name and a tooltip");
  check(window.sidebar_widget()->isAncestorOf(box), "it is in the sidebar");
  check(box->nextInFocusChain() == window.nav_filter(), "Tab goes from the selector to the filter");
  check(window.focusWidget() == window.nav_filter(), "typing still starts in the filter, not in the selector");
  check(window.nav_tree()->rootIsDecorated() && rule_of(window) == nullptr &&
            window.visible_nav_item_count() == every,
        "All Screens is the grouped sidebar, with no line");

  // What a person does: a key on the selector, here from the last choice to the one above it.
  press(box, Qt::Key_Up);
  check(window.nav_desk() == "crew" && listed(window) == with_pinned(desk("crew").screens),
        "a key on the selector opens that desk (" + window.nav_desk() + ")");
  window.set_nav_desk("all");
}

void test_desk_list(MainWindow& window, SettingsStore& settings) {
  window.navigate_to("tasks");  // pinned, so every desk lists it
  const std::string was_open = window.active_screen_id();
  window.set_nav_desk("review");
  QApplication::processEvents();
  check(window.nav_desk() == "review" && window.nav_desk_box()->currentText() == "Art Desk",
        "choosing a desk shows it in the selector");
  check(listed(window) == with_pinned(desk("review").screens),
        "Art Desk lists the pinned screens, then its own: " + joined(listed(window)));
  check(window.active_screen_id() == was_open, "choosing a desk opens no screen");
  check(settings.value("ui.nav_desk") == "review", "the choice is saved");

  const QTreeWidget* tree = window.nav_tree();
  QTreeWidgetItem* rule = rule_of(window);
  check(tree->currentItem() && id_of(tree->currentItem()) == "tasks" && tree->currentItem()->isSelected(),
        "the open screen is the selected row of the desk's list");
  check(!tree->rootIsDecorated(), "a desk's list has no room for group arrows");
  check(tree->topLevelItemCount() == 13, "twelve screens and one line, with no group above them");
  check(rule && tree->indexOfTopLevelItem(rule) == 3, "the line is under the three pinned screens");
  check(rule && rule->flags() == Qt::NoItemFlags && id_of(rule).empty(),
        "the line is no screen and cannot be chosen");
  check(rule && rule->sizeHint(0).height() == 9, "the line's row is 4 + 1 + 4 px at Comfortable");
  check(!window.nav_screen_items().front()->sizeHint(0).isValid() &&
            !window.nav_screen_items().back()->sizeHint(0).isValid(),
        "and only the line's row is given a height");

  // The pinned screens keep their badges in a desk.
  window.set_tasks_unread_count(3);
  check(window.nav_item_text("tasks") == "Tasks (3)", "Tasks shows its count in a desk");
  window.set_nav_desk("game");
  check(window.nav_item_text("tasks") == "Tasks (3)", "and keeps it when another desk opens");
  window.set_tasks_unread_count(0);
  check(window.nav_item_text("tasks") == "Tasks", "and loses it when nothing is unread");
  window.set_questions_waiting_count(2);
  check(window.nav_item_text("bus") == "Agent Bus & Questions (2)", "the bus shows its count in a desk");
  window.set_nav_desk("train");
  check(window.nav_item_text("bus") == "Agent Bus & Questions (2)", "and keeps it when another desk opens");
  window.set_questions_waiting_count(0);
  window.set_nav_desk("game");
  check(window.nav_item_text("bus") == "Agent Bus & Questions", "the bus is listed by its label");
  check(listed(window) == with_pinned(desk("game").screens), "Game Desk lists its own: " + joined(listed(window)));
  check(window.nav_item_text("review").isEmpty(), "a screen of another desk is not listed");

  for (const NavDesk& each : nav_desks()) {
    window.set_nav_desk(each.id);
    check(listed(window) == with_pinned(each.screens), each.label + " lists its screens in order");
    check(window.visible_nav_item_count() == static_cast<int>(3 + each.screens.size()),
          each.label + " counts its pinned and own screens");
  }
  // A click on a row of a desk's list opens it: these rows have no group above them.
  window.set_nav_desk("review");
  for (QTreeWidgetItem* row : window.nav_screen_items()) {
    if (id_of(row) == "blind") emit window.nav_tree()->itemClicked(row, 0);
  }
  check(window.active_screen_id() == "blind" && window.selected_nav_screen_id() == "blind",
        "a click on a desk's row opens that screen (" + window.active_screen_id() + ")");

  window.set_nav_desk("nonsense");
  check(window.nav_desk() == "all" && settings.value("ui.nav_desk") == "all", "an unknown desk is All Screens");
}

void test_jumps(MainWindow& window, SettingsStore& settings) {
  window.set_nav_desk("review");
  g_said.clear();
  if (QLabel* line = status_label(window)) line->setText("as it was");
  window.nav_screen_items().front()->setData(0, kMark, 1);
  check(window.navigate_to("blind") && window.nav_desk() == "review" && window.selected_nav_screen_id() == "blind",
        "a screen of the open desk opens, selected, on that desk");
  check(window.nav_screen_items().front()->data(0, kMark).toInt() == 1,
        "a jump that keeps the desk leaves the sidebar's rows as they are");
  check(window.navigate_to("tasks") && window.nav_desk() == "review" && window.selected_nav_screen_id() == "tasks",
        "a pinned screen opens on the open desk");
  check(window.navigate_to("jobs") && window.nav_desk() == "review", "Job Queue stays on Art Desk");
  check(g_said.empty() && status_line(window) == "as it was",
        "nothing is said while the desk stays (" + status_line(window) + ")");
  check(window.navigate_to("stats") && window.nav_desk() == "game" && window.selected_nav_screen_id() == "stats",
        "a screen of another desk opens that desk and is selected there");
  check(window.nav_desk_box()->currentText() == "Game Desk" && settings.value("ui.nav_desk") == "game",
        "the selector and the saved choice follow");
  check(status_line(window) == "Sidebar: Game Desk", "the status line says which desk the jump opened (" +
                                                         status_line(window) + ")");
  check(g_said == said("Sidebar: Game Desk"), "and a screen reader is told, once");
  check(listed(window) == with_pinned(desk("game").screens), "the sidebar lists the new desk");
  check(window.navigate_to("cast") && window.nav_desk() == "game", "Cast stays on Game Desk");

  // The palette's own line names the desk too when its jump opened another, and only then.
  CommandPaletteDialog* palette = window.open_command_palette();
  palette->set_query("go to blind");
  QApplication::processEvents();
  const bool to_blind = palette->selected_entry_id() == "screen.blind" && palette->execute_selected();
  check(to_blind && window.nav_desk() == "review", "the palette jumps to Blind, on Art Desk");
  check(status_line(window) == "Jumped to Blind · sidebar: Art Desk",
        "and says so on the status line (" + status_line(window) + ")");
  // The used palette goes when the event loop next turns; only then does a new one open.
  QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  palette = window.open_command_palette();
  palette->set_query("go to review");
  QApplication::processEvents();
  const bool jumped = palette->selected_entry_id() == "screen.review" && palette->execute_selected();
  check(jumped && status_line(window) == "Jumped to Review",
        "a palette jump that keeps the desk names only the screen (" + status_line(window) + ")");
  QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  window.set_nav_desk("game");  // Cast is on two desks: back to the one this test was on
  window.navigate_to("cast");
  check(window.navigate_to("jobs") && window.nav_desk() == "review",
        "Job Queue opened from a desk without it shows the first desk that lists it");
  // An alias lands on a screen; the desk is that screen's.
  check(window.navigate_to("agents") && window.active_screen_id() == "ca-home" && window.nav_desk() == "crew",
        "an alias opens the desk of the screen it lands on");
  g_said.clear();
  window.set_nav_desk("all");
  check(g_said.empty(), "a desk chosen in the selector is not announced: the selector says it");
  window.nav_screen_items().front()->setData(0, kMark, 1);
  check(window.navigate_to("stats") && window.nav_desk() == "all" && window.selected_nav_screen_id() == "stats",
        "All Screens stays, whatever opens");
  check(window.nav_screen_items().front()->data(0, kMark).toInt() == 1, "and its rows are left as they are");
}

void test_filter_and_keys(MainWindow& window, int every) {
  window.set_nav_desk("review");
  window.navigate_to("review");
  window.set_nav_filter("stats");
  QApplication::processEvents();
  check(!window.nav_item_text("stats").isEmpty(), "the filter finds a screen of another desk");
  check(window.nav_tree()->rootIsDecorated() && rule_of(window) == nullptr &&
            id_of(window.nav_tree()->topLevelItem(0)).empty(),
        "what it finds is under the groups");
  check(window.nav_desk() == "review", "searching does not change the desk");
  // Another desk chosen while the filter holds text: the search stays, the desk waits under it.
  window.set_nav_desk("crew");
  check(!window.nav_item_text("stats").isEmpty() && window.nav_tree()->rootIsDecorated() &&
            window.nav_filter()->text() == "stats",
        "a desk chosen during a search leaves what was found on show");
  window.set_nav_filter("");
  QApplication::processEvents();
  check(listed(window) == with_pinned(desk("crew").screens), "an empty filter is then that desk's list");
  window.set_nav_desk("review");

  window.set_nav_filter("stats");
  press(window.nav_filter(), Qt::Key_Return);
  check(window.active_screen_id() == "stats" && window.nav_desk() == "game" && window.nav_filter()->text().isEmpty(),
        "Return opens what the filter found, on its desk, and clears the filter");

  // Down from the last pinned screen steps over the line.
  window.set_nav_desk("review");
  QTreeWidget* tree = window.nav_tree();
  tree->setCurrentItem(window.nav_screen_items().at(2));
  press(tree, Qt::Key_Down);
  check(id_of(tree->currentItem()) == "review", "Down from the bus reaches the desk's first screen");
  press(tree, Qt::Key_Up);
  check(id_of(tree->currentItem()) == "bus", "Up goes back over the line");

  // Next screen walks every screen, whatever the desk; the desk follows.
  window.navigate_to("review");
  Ids seen;
  for (int i = 0; i < every; ++i) {
    if (!run_command(window, "global.screen.next")) break;
    seen.push_back(window.active_screen_id());
    const std::string open = window.nav_desk();
    if (window.active_screen_id() == "today") check(open == "all", "Today opens on All Screens");
    if (open != "all" && window.selected_nav_screen_id() != window.active_screen_id()) {
      check(false, "after Next the open screen " + window.active_screen_id() + " is selected on " + open);
    }
  }
  std::sort(seen.begin(), seen.end());
  check(static_cast<int>(std::unique(seen.begin(), seen.end()) - seen.begin()) == every,
        "Next Screen reaches every screen from a desk");
  check(window.active_screen_id() == "review" && window.nav_desk() == "all",
        "cycling returns to Review and keeps All Screens after Today");
}

void test_setting_and_theme(MainWindow& window, SettingsStore& settings) {
  window.navigate_to("overview");
  settings.set_string("ui.nav_desk", "train");
  QApplication::processEvents();
  check(window.nav_desk() == "train" && listed(window) == with_pinned(desk("train").screens),
        "a desk set elsewhere opens here");
  check(!settings.set_value("ui.nav_desk", "Training Desk") && window.nav_desk() == "train",
        "a value that is no desk is refused");

  QTreeWidgetItem* rule = rule_of(window);
  ThemeOptions options = window.current_theme_options();
  options.density = UiDensity::Compact;
  window.apply_theme_options(options, false);
  QApplication::processEvents();
  check(rule_of(window) == rule && rule && rule->sizeHint(0).height() == 5,
        "the line's row is 2 + 1 + 2 px at Compact");
  options.density = UiDensity::Spacious;
  window.apply_theme_options(options, false);
  QApplication::processEvents();
  check(rule && rule->sizeHint(0).height() == 13, "and 6 + 1 + 6 px at Spacious");
  // The line goes with its list: All Screens has none, and a density change there finds none.
  window.set_nav_desk("all");
  options.density = UiDensity::Comfortable;
  window.apply_theme_options(options, false);
  QApplication::processEvents();
  window.set_nav_desk("game");
  check(rule_of(window) && rule_of(window)->sizeHint(0).height() == 9,
        "a desk opened after All Screens has its line at the density in force");

  // The palette's commands, with the sidebar hidden too.
  window.set_sidebar_collapsed(true);
  g_said.clear();
  check(run_command(window, "global.desk.collect") && window.nav_desk() == "collect",
        "the palette opens a desk while the sidebar is hidden");
  check(window.is_sidebar_collapsed(), "and leaves it hidden");
  check(status_line(window) == "Sidebar: Source Desk" && g_said == said("Sidebar: Source Desk"),
        "with the sidebar out of sight, the status line and a screen reader say which desk (" +
            status_line(window) + ")");
  window.set_sidebar_collapsed(false);
  check(listed(window) == with_pinned(desk("collect").screens), "shown again, the sidebar lists that desk");
  check(run_command(window, "global.desk.all") && window.nav_desk() == "all", "the palette shows All Screens");
  int commands = 0;
  for (const auto& entry : window.collect_palette_entries()) {
    if (entry.id.rfind("global.desk.", 0) != 0) continue;
    ++commands;
    const std::string id = entry.id.substr(12);
    check(entry.label == (id == "all" ? "Sidebar: Show All Screens" : "Sidebar: Open " + desk_label(id)),
          "the command for " + id + " reads '" + entry.label + "'");
  }
  check(commands == 7, "one command for each choice");
}

void test_settings_dialog(MainWindow& window, SettingsStore& settings) {
  window.findChild<QPushButton*>("headerSettings")->click();
  QApplication::processEvents();
  auto* dialog = window.findChild<QDialog*>("applicationSettings");
  auto* box = dialog ? dialog->findChild<QComboBox*>("ui.nav_desk") : nullptr;
  check(box && box->count() == 7 && box->currentData().toString() == "all", "Application Settings offers the desk");
  // Without its choices the rest would leave the dialog unsaved, and closing it asks a question
  // that nobody here answers.
  if (!box || box->count() != 7) return;
  box->setCurrentIndex(box->findData("crew"));
  check(window.nav_desk() == "all", "a choice there waits for Update");
  dialog->findChild<QPushButton*>("settingsUpdate")->click();
  QApplication::processEvents();
  check(window.nav_desk() == "crew" && settings.value("ui.nav_desk") == "crew", "Update opens the desk and saves it");
  dialog->reject();
}

// What a person sees of it, so the window is on show: a list that never was has no real places.
void test_on_show(MainWindow& window) {
  window.resize(1280, 800);
  window.show();
  ThemeOptions options = window.current_theme_options();
  for (const UiDensity density : {UiDensity::Comfortable, UiDensity::Compact, UiDensity::Spacious}) {
    options.density = density;
    window.apply_theme_options(options, false);
    QApplication::processEvents();
    check(window.nav_desk() == "all" || rule_keeps_to_its_row(window),
          "the line follows a change of density to " + density_id(density));
    for (const NavDesk& each : nav_desks()) {
      window.set_nav_desk(each.id);
      QApplication::processEvents();
      check(rule_keeps_to_its_row(window),
            each.label + " shows its first screen, not covered by the line, at " + density_id(density));
    }
    options.font_scale = 2.0;
    window.apply_theme_options(options, false);
    QApplication::processEvents();
    const std::string cut = cut_desk_name(window);
    check(cut.empty(), "every name fits the selector at 200% text, " + density_id(density) + ": " + cut);
    options.font_scale = 1.0;
  }
  options.density = UiDensity::Comfortable;
  window.apply_theme_options(options, false);
  window.set_nav_desk("all");
  window.hide();
}

}  // namespace

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  std::setlocale(LC_NUMERIC, "C");
  QAccessible::installUpdateHandler(hear);

  const auto root = std::filesystem::temp_directory_path() / ("ca-nav-desks-" + std::to_string(::getpid()));
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
  std::filesystem::create_directories(root, ec);
  {
    SettingsStore settings(SettingsStore::default_path(root));
    ApiClient api(root);
    ServerLauncher launcher(root, "127.0.0.1", 18879);
    {
      MainWindow window(&api, &settings, &launcher, root.string(), root.string());
      QApplication::processEvents();
      const int every = window.visible_nav_item_count();
      test_selector(window, every);
      test_desk_list(window, settings);
      test_jumps(window, settings);
      test_filter_and_keys(window, every);
      test_setting_and_theme(window, settings);
      test_settings_dialog(window, settings);
      window.navigate_to("ca-chat");
      window.set_nav_desk("crew");
    }
    // The next window opens on the saved desk.
    MainWindow again(&api, &settings, &launcher, root.string(), root.string());
    QApplication::processEvents();
    check(again.nav_desk() == "crew" && again.nav_desk_box()->currentText() == "Agent Desk",
          "a new window opens on the saved desk (" + again.nav_desk() + ", at " + again.active_screen_id() + ")");
    check(listed(again) == with_pinned(desk("crew").screens), "and lists it");

    // With the sidebar hidden, typing must not start in the filter nobody can see.
    again.set_sidebar_collapsed(true);
    {
      MainWindow hidden_bar(&api, &settings, &launcher, root.string(), root.string());
      hidden_bar.show();
      hidden_bar.activateWindow();
      for (int i = 0; i < 20 && !QApplication::focusWidget(); ++i) {
        QApplication::processEvents(QEventLoop::AllEvents, 20);
      }
      const QWidget* typing = QApplication::focusWidget();
      check(hidden_bar.is_sidebar_collapsed(), "a new window keeps the sidebar hidden");
      check(typing && typing->isVisible() && !hidden_bar.sidebar_widget()->isAncestorOf(typing),
            std::string("with the sidebar hidden, the keyboard starts on a control that shows (") +
                (typing ? typing->metaObject()->className() : "nothing") + ")");
    }
    again.set_sidebar_collapsed(false);

    // No settings store: nothing is saved, and the selector still says what the sidebar shows.
    MainWindow bare(&api, nullptr, &launcher, root.string(), root.string());
    check(bare.nav_desk() == "all" && bare.nav_desk_box()->currentText() == "All Screens",
          "a window with no settings store shows All Screens (" +
              bare.nav_desk_box()->currentText().toStdString() + ")");
    bare.set_nav_desk("game");
    check(bare.nav_desk() == "game" && listed(bare) == with_pinned(desk("game").screens), "and still opens a desk");
    test_on_show(bare);
  }
  std::filesystem::remove_all(root, ec);
  std::cout << "nav_desks_gui_test: " << (g_checks - g_failures) << "/" << g_checks << " passed\n";
  return g_failures == 0 ? 0 : 1;
}
