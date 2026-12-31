// The command palette and the shortcut help take every colour and size from the theme of the
// window they belong to: a person's own colours reach them, a theme change repaints them while
// they are open, and the text scale reaches their text. Colours are read off the painted
// pixels, in places that are a flat fill.
#include <QApplication>
#include <QFontMetrics>
#include <QFrame>
#include <QGridLayout>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMargins>
#include <QPixmap>
#include <QVBoxLayout>
#include <QWidget>

#include <unistd.h>

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

#include "app/command_palette_dialog.hpp"
#include "app/main_window.hpp"
#include "app/server_launcher.hpp"
#include "app/shortcut_help_dialog.hpp"
#include "core/settings_store.hpp"
#include "core/theme.hpp"
#include "core/theme_metrics.hpp"
#include "net/api_client.hpp"
#include "screens/curate/curate_screen.hpp"
#include "screens/research/research_runs_panel.hpp"
#include "screens/research/research_screen.hpp"
#include "support/isolated_settings.hpp"
#include "ui/theme/theme_colors.hpp"
#include "ui/theme/theme_metrics.hpp"

using namespace rp::dashboard;

namespace {

int g_checks = 0;
int g_failures = 0;
int g_size_warnings = 0;

void check(bool cond, const std::string& label) {
  ++g_checks;
  if (!cond) {
    std::cerr << "FAIL: " << label << "\n";
    ++g_failures;
  }
}

void count_size_warnings(QtMsgType, const QMessageLogContext&, const QString& message) {
  if (message.contains(QStringLiteral("theme_px")) || message.contains(QStringLiteral("theme_gaps"))) {
    ++g_size_warnings;
  }
}

// What MainWindow::apply_theme_options does to its window.
void apply(QWidget* window, const ThemeOptions& options) {
  window->setProperty("theme_id", QString::fromStdString(options.theme_id));
  window->setProperty(ui::kThemeColorsProperty, ui::theme_colors_map(options));
  window->setProperty(ui::kThemeMetricsProperty, ui::theme_metrics_map(options));
  window->setStyleSheet(QString::fromStdString(stylesheet_for_theme(options)));
  QApplication::processEvents();
}

ThemeOptions own_colours(const char* theme, const char* accent, const char* window, const char* surface,
                         const char* input) {
  ThemeOptions o;
  o.theme_id = theme;
  o.colors[theme] = {{"accent", accent}, {"window_bg", window}, {"surface", surface}, {"surface_alt", input}};
  return o;
}

QColor token(const ThemeOptions& options, const char* name) {
  return QColor(QString::fromStdString(resolved_palette(options).at(name)));
}

// The pixel of `top` under a point of one of its children.
QColor pixel(QWidget* top, const QWidget* child, QPoint in_child) {
  const QImage image = top->grab().toImage();
  const QPoint at = child->mapTo(top, in_child);
  return image.rect().contains(at) ? image.pixelColor(at) : QColor();
}

std::string name_of(const QColor& c) { return c.isValid() ? c.name().toStdString() : "none"; }

int distance(const QColor& a, const QColor& b) {
  return std::abs(a.red() - b.red()) + std::abs(a.green() - b.green()) + std::abs(a.blue() - b.blue());
}

// The colour text is written in: of the pixels in `area` of a child, the one furthest from
// the fill it stands on.
QColor ink(QWidget* top, const QWidget* child, QRect area, const QColor& fill) {
  const QImage image = top->grab().toImage();
  area.translate(child->mapTo(top, QPoint(0, 0)));
  QColor best = fill;
  for (int y = area.top(); y <= area.bottom(); ++y) {
    for (int x = area.left(); x <= area.right(); ++x) {
      if (!image.rect().contains(x, y)) continue;
      const QColor at = image.pixelColor(x, y);
      if (distance(at, fill) > distance(best, fill)) best = at;
    }
  }
  return best;
}

void expect_ink(QWidget* top, const QWidget* child, QRect area, const QColor& fill, const QColor& want,
                const std::string& label) {
  const QColor got = ink(top, child, area, fill);
  check(distance(got, want) <= 36, label + ": wanted about " + name_of(want) + ", written in " + name_of(got));
}

void expect_pixel(QWidget* top, const QWidget* child, QPoint in_child, const QColor& want,
                  const std::string& label) {
  const QColor got = pixel(top, child, in_child);
  check(got == want, label + ": wanted " + name_of(want) + ", painted " + name_of(got));
}

std::vector<PaletteEntry> entries() {
  PaletteEntry plain;
  plain.id = "one";
  plain.label = "Alpha";
  PaletteEntry keyed;
  keyed.id = "two";
  keyed.label = "Beta";
  keyed.category = "Screens";
  keyed.shortcut = "Ctrl+B";
  PaletteEntry last;
  last.id = "three";
  last.label = "Gamma";
  return {plain, keyed, last};
}

void test_command_palette(QWidget* window) {
  // Selected text is the plain text colour unless a person chooses another; here they did, so
  // the two can be told apart.
  ThemeOptions first = own_colours("velvet", "#11aa77", "#101418", "#18202a", "#202c3a");
  first.colors["velvet"]["selection_text"] = "#ffe14d";
  check(token(first, "accent") == QColor("#11aa77") && token(first, "bg") == QColor("#101418") &&
            token(first, "selection_text") == QColor("#ffe14d"),
        "the chosen colours are in the resolved palette");
  apply(window, first);

  CommandPaletteDialog dialog(entries(), [](const PaletteEntry&) {}, window);
  dialog.show();
  QApplication::processEvents();
  auto* list = dialog.findChild<QListWidget*>(QStringLiteral("paletteList"));
  auto* search = dialog.findChild<QLineEdit*>(QStringLiteral("paletteSearch"));
  check(list != nullptr && search != nullptr && list->count() == 3, "the palette lists its three entries");
  if (!list || !search || list->count() != 3) return;
  check(dialog.selected_entry_id() == "one", "the first entry is selected");

  // Right of the label and clear of any key cap: nothing but the row's own fill.
  const auto row_point = [list](int row) {
    const QRect r = list->visualItemRect(list->item(row));
    return QPoint(r.right() - 40, r.center().y());
  };
  // The left part of a row with no category: the label and nothing else.
  const auto label_area = [list](int row) {
    const QRect r = list->visualItemRect(list->item(row));
    return QRect(r.left() + 4, r.top() + 4, 120, r.height() - 8);
  };
  const auto look = [&](const ThemeOptions& options, const std::string& when) {
    expect_pixel(&dialog, &dialog, QPoint(3, 3), token(options, "bg"), "palette ground " + when);
    expect_pixel(&dialog, list->viewport(), row_point(0), token(options, "selection_bg"),
                 "the selected row is filled like a selected row anywhere " + when);
    expect_pixel(&dialog, list->viewport(), row_point(2), token(options, "surface_alt"),
                 "an idle row shows the list's input colour " + when);
    expect_ink(&dialog, list->viewport(), label_area(0), token(options, "selection_bg"),
               token(options, "selection_text"), "the selected label " + when);
    expect_ink(&dialog, list->viewport(), label_area(2), token(options, "surface_alt"), token(options, "text"),
               "an idle label " + when);
    // The middle row has a category at the left and a key at the right, each on a raised plate.
    // Inside a plate's padding, clear of its text and its border:
    const QRect keyed = list->visualItemRect(list->item(1));
    const int inset = resolved_metrics(options).at("space_md");
    expect_pixel(&dialog, list->viewport(), QPoint(keyed.right() - inset - 4, keyed.center().y()),
                 token(options, "surface"), "a key cap is a raised plate " + when);
    expect_pixel(&dialog, list->viewport(), QPoint(keyed.left() + inset + 3, keyed.center().y()),
                 token(options, "surface"), "and so is a category " + when);
  };
  look(first, "with a person's own colours");

  // A theme change while the palette is open.
  ThemeOptions second = own_colours("parchment", "#0a7d4c", "#f1f4ee", "#fbfdf8", "#e6ecdf");
  second.colors["parchment"]["selection_text"] = "#7a0030";
  apply(window, second);
  look(second, "after a theme change");

  // The text scale reaches the query, the most read text in the dialog, and the title.
  auto* title = dialog.findChild<QLabel*>(QStringLiteral("paletteTitle"));
  check(title && title->property("textRole").toString() == QStringLiteral("title") &&
            title->font().pixelSize() == 16 && title->font().bold(),
        "the title is 16 px bold");
  check(search->font().pixelSize() == resolved_metrics(second).at("fs_title"),
        "the query is set in the title size (" + std::to_string(search->font().pixelSize()) + ")");
  const int normal = list->visualItemRect(list->item(0)).height();
  check(normal == resolved_metrics(second).at("row_height") + resolved_metrics(second).at("space_xl"),
        "a row is the density's row height and a gap (" + std::to_string(normal) + ")");
  ThemeOptions large = second;
  large.font_scale = 2.0;
  apply(window, large);
  check(search->font().pixelSize() == 32 && title->font().pixelSize() == 32,
        "at 200% the query and the title are 32 px (" + std::to_string(search->font().pixelSize()) + ")");
  const int tall = list->visualItemRect(list->item(0)).height();
  QFont body = list->font();
  body.setPixelSize(26);
  check(tall > normal && tall >= QFontMetrics(body).height() + 16,
        "rows grow so 26 px text keeps its room (" + std::to_string(tall) + ")");
  ThemeOptions compact = second;
  compact.density = UiDensity::Compact;
  apply(window, compact);
  check(list->visualItemRect(list->item(0)).height() == 26 + 6, "and follow the density");
  // The palette was open through that change: its own margins moved with it.
  check(dialog.layout()->contentsMargins() == QMargins(8, 6, 8, 6) && dialog.layout()->spacing() == 5,
        "at Compact the open palette's margins and gaps are Compact's");
  apply(window, second);
  check(list->visualItemRect(list->item(0)).height() == normal, "back at 100%, rows are as before");
  check(dialog.layout()->contentsMargins() == QMargins(16, 12, 16, 12) && dialog.layout()->spacing() == 10,
        "and so are its margins and gaps");

  // A palette opened at 200% starts larger, so the same words fit, but inside its window.
  check(dialog.size() == QSize(650, 440), "at 100% the palette opens at 650 by 440");
  apply(window, large);
  CommandPaletteDialog big(entries(), [](const PaletteEntry&) {}, window);
  check(big.width() == window->width() * 9 / 10 && big.height() == window->height() * 9 / 10,
        "at 200% it opens at nine tenths of a 1100 by 760 window (" + std::to_string(big.width()) + " by " +
            std::to_string(big.height()) + ")");
  ThemeOptions half_again = second;
  half_again.font_scale = 1.5;
  apply(window, half_again);
  CommandPaletteDialog medium(entries(), [](const PaletteEntry&) {}, window);
  // 20 px text is 20/13 of the plain size: 1000 by 677, and the width stops at nine tenths of 1100.
  check(medium.size() == QSize(990, 677), "at 150% it opens at 990 by 677 (" + std::to_string(medium.width()) +
                                              " by " + std::to_string(medium.height()) + ")");
  apply(window, second);
}

void test_palette_search_and_ranking(QWidget* window) {
  ThemeOptions theme = own_colours("velvet", "#11aa77", "#101418", "#18202a", "#202c3a");
  apply(window, theme);

  std::vector<PaletteEntry> rows = entries();
  const auto tasks = palette_task_entries(R"({"tasks":[{"id":"t-9","title":"Paint the keep"}]})");
  rows.insert(rows.end(), tasks.begin(), tasks.end());
  CommandPaletteDialog dialog(rows, [](const PaletteEntry&) {}, window);
  dialog.show();
  QApplication::processEvents();
  check(dialog.result_count() == 3, "empty query still hides the task row");
  dialog.set_query(QStringLiteral("Paint the keep"));
  QApplication::processEvents();
  check(dialog.result_count() >= 1 && dialog.selected_entry_id() == "task.t-9",
        "typing a task title selects that task");

  PaletteUsage usage;
  note_palette_use(usage, "three");
  dialog.set_query(QString());
  dialog.set_usage(usage);
  QApplication::processEvents();
  check(dialog.selected_entry_id() == "three", "a recently chosen row is first on an empty query");
}

const PaletteEntry* palette_entry_by_id(const std::vector<PaletteEntry>& entries, const std::string& id) {
  for (const auto& entry : entries) {
    if (entry.id == id) return &entry;
  }
  return nullptr;
}

void test_palette_route_params() {
  const auto root =
      std::filesystem::temp_directory_path() / ("ca-palette-route-" + std::to_string(::getpid()));
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
  std::filesystem::create_directories(root, ec);
  SettingsStore settings(SettingsStore::default_path(root));
  ApiClient api(root);
  ServerLauncher launcher(root, "127.0.0.1", 18891);
  MainWindow window(&api, &settings, &launcher, root.string(), root.string());
  QApplication::processEvents();

  check(window.navigate_to(NavigationRequest{"research", {{"run", "velvet-sweep"}}}),
        "open Research on a named run");
  QApplication::processEvents();
  const auto from_run = window.collect_palette_entries();
  const PaletteEntry* report = palette_entry_by_id(from_run, "screen.report_card");
  const PaletteEntry* review = palette_entry_by_id(from_run, "screen.review");
  check(report && report->params.count("run") && report->params.at("run") == "velvet-sweep",
        "plain Go to Report Card carries the current run");
  check(review && review->params.count("run") == 0, "plain Go to Review does not carry a run");
  Screen* research_screen = window.screen_by_id("research");
  auto* research =
      research_screen ? qobject_cast<research::ResearchWidget*>(research_screen->widget()) : nullptr;
  if (research && research->runs()) research->runs()->select_run(QStringLiteral("next-run"));
  const auto changed_run = window.collect_palette_entries();
  const auto* next_report = palette_entry_by_id(changed_run, "screen.report_card");
  check(next_report && next_report->params.count("run") && next_report->params.at("run") == "next-run",
        "the selected run supersedes the initial Research route");

  check(window.navigate_to(NavigationRequest{"curate", {{"set", "set-9"}}}), "open Curate on a named set");
  QApplication::processEvents();
  const auto from_set = window.collect_palette_entries();
  const PaletteEntry* dataset = palette_entry_by_id(from_set, "screen.dataset");
  check(dataset && dataset->params.count("set") && dataset->params.at("set") == "set-9",
        "plain Go to Dataset carries the current set");
  Screen* curate_screen = window.screen_by_id("curate");
  auto* curate = curate_screen ? qobject_cast<curate::CurateWidget*>(curate_screen->widget()) : nullptr;
  if (curate) {
    curate->apply_art_set_json(R"({"id":"next-set","name":"Next","created":"t","counts":{},"images":[]})");
  }
  const auto changed_set = window.collect_palette_entries();
  const auto* next_dataset = palette_entry_by_id(changed_set, "screen.dataset");
  check(next_dataset && next_dataset->params.count("set") && next_dataset->params.at("set") == "next-set",
        "the selected set supersedes the initial Curate route");
  check(window.navigate_to(NavigationRequest{"curate", {{"set", "pending"}}}), "request another set");
  const auto pending = window.collect_palette_entries();
  const auto* pending_dataset = palette_entry_by_id(pending, "screen.dataset");
  check(pending_dataset && pending_dataset->params.count("set") &&
            pending_dataset->params.at("set") == "pending",
        "the palette follows the requested set before its details arrive");

  check(window.navigate_to(NavigationRequest{"tasks", {{"open", "t-9"}}}), "open Tasks on a named card");
  QApplication::processEvents();
  const auto from_task = window.collect_palette_entries();
  const PaletteEntry* tasks = palette_entry_by_id(from_task, "screen.tasks");
  check(tasks && tasks->params.count("open") && tasks->params.at("open") == "t-9",
        "plain Go to Tasks carries the open task");

  check(window.navigate_to("research"), "open Research with an empty route");
  QApplication::processEvents();
  check(window.active_route().params.count("run") == 0 || window.active_route().params.at("run").empty(),
        "Research route starts without a run");
  research_screen = window.screen_by_id("research");
  research = research_screen ? qobject_cast<research::ResearchWidget*>(research_screen->widget()) : nullptr;
  check(research && research->runs(), "Research exposes the runs panel");
  if (research && research->runs()) research->runs()->select_run(QStringLiteral("live-run"));
  const auto from_live_run = window.collect_palette_entries();
  const PaletteEntry* live_report = palette_entry_by_id(from_live_run, "screen.report_card");
  check(live_report && live_report->params.count("run") && live_report->params.at("run") == "live-run",
        "a selected Research run fills jump params when the route is empty");
  bool live_context_run = false;
  bool live_research_label = false;
  bool raw_research_label = false;
  for (const auto& entry : from_live_run) {
    if (entry.id.rfind("context.research.", 0) != 0) continue;
    if (entry.label.find("From research") != std::string::npos ||
        entry.label.find("report_card") != std::string::npos) {
      raw_research_label = true;
    }
    if (entry.screen_id == "report_card" && entry.params.count("run") &&
        entry.params.at("run") == "live-run") {
      live_context_run = true;
    }
    if (entry.screen_id == "report_card" && entry.label.find("Report Card") != std::string::npos &&
        entry.label.find("From Research") != std::string::npos) {
      live_research_label = true;
    }
  }
  check(live_context_run, "context destinations carry a Research run that is not yet on the route");
  check(live_research_label && !raw_research_label,
        "context destinations use the live Research label");

  check(window.navigate_to("curate"), "open Curate with an empty route");
  QApplication::processEvents();
  check(window.active_route().params.count("set") == 0 || window.active_route().params.at("set").empty(),
        "Curate route starts without a set");
  curate_screen = window.screen_by_id("curate");
  curate = curate_screen ? qobject_cast<curate::CurateWidget*>(curate_screen->widget()) : nullptr;
  check(curate != nullptr, "Curate exposes its widget");
  if (curate) {
    curate->apply_art_set_json(
        R"({"id":"live-set","name":"Live Set","created":"t","counts":{},"images":[]})");
  }
  const auto from_live_set = window.collect_palette_entries();
  const PaletteEntry* live_dataset = palette_entry_by_id(from_live_set, "screen.dataset");
  check(live_dataset && live_dataset->params.count("set") && live_dataset->params.at("set") == "live-set",
        "a selected Curate set fills jump params when the route is empty");

  window.hide();
  std::filesystem::remove_all(root, ec);
}

void test_shortcut_help(QWidget* window) {
  const ThemeOptions first = own_colours("obsidian", "#ff8800", "#0b0f14", "#141b24", "#1d2733");
  apply(window, first);
  std::vector<ShortcutGroup> groups(2);
  groups[0].title = "Global";
  groups[0].items = {{"Ctrl+K", "Open the command palette", ""}, {"F1", "Show this list", ""}};
  groups[1].title = "Review";
  groups[1].items = {{"K", "Keep the open image", ""}};

  ShortcutHelpDialog dialog("Review", groups, window);
  dialog.show();
  QApplication::processEvents();

  std::vector<QLabel*> keycaps;
  std::vector<QLabel*> titles;
  std::vector<QLabel*> descriptions;
  for (QLabel* label : dialog.findChildren<QLabel*>()) {
    if (label->property("keycap").toBool()) keycaps.push_back(label);
    else if (label->property("textRole").toString() == QStringLiteral("section")) titles.push_back(label);
    else if (label->property("onSurface").toBool()) descriptions.push_back(label);
  }
  std::vector<QFrame*> cards;
  for (QFrame* frame : dialog.findChildren<QFrame*>()) {
    if (frame->property("card").toBool()) cards.push_back(frame);
  }
  check(keycaps.size() == 3, "three key caps (" + std::to_string(keycaps.size()) + ")");
  check(cards.size() == 2 && titles.size() == 2, "two cards, each with a section title");
  check(descriptions.size() == 3, "three descriptions (" + std::to_string(descriptions.size()) + ")");
  if (keycaps.size() != 3 || cards.size() != 2 || titles.size() != 2 || descriptions.size() != 3) return;

  auto* filter = dialog.findChild<QLineEdit*>(QStringLiteral("shortcutFilter"));
  const auto look = [&](const ThemeOptions& options, const std::string& when) {
    expect_pixel(&dialog, &dialog, QPoint(3, 3), token(options, "bg"), "help ground " + when);
    expect_pixel(&dialog, cards[0], QPoint(cards[0]->width() / 2, 4), token(options, "surface"),
                 "a card is the surface colour " + when);
    expect_pixel(&dialog, keycaps[0], QPoint(4, keycaps[0]->height() / 2), token(options, "surface_alt"),
                 "a key cap is the input colour " + when);
    // Text on a card shows the card: the corner of a label, where no letter reaches.
    expect_pixel(&dialog, descriptions[0], QPoint(descriptions[0]->width() - 2, 1), token(options, "surface"),
                 "a description has no fill of its own " + when);
    expect_pixel(&dialog, titles[0], QPoint(titles[0]->width() - 2, 1), token(options, "surface"),
                 "nor has a section title " + when);
    expect_ink(&dialog, keycaps[0], keycaps[0]->rect().adjusted(3, 3, -3, -3), token(options, "surface_alt"),
               token(options, "text"), "a key's name " + when);
    expect_ink(&dialog, titles[0], titles[0]->rect(), token(options, "surface"), token(options, "text_secondary"),
               "a section title " + when);
    if (filter) {
      expect_pixel(&dialog, filter, QPoint(5, filter->height() / 2), token(options, "surface_alt"),
                   "the filter is an input like any other " + when);
    }
  };
  look(first, "with a person's own colours");
  const ThemeOptions second = own_colours("velvet", "#22c3a6", "#15121a", "#1f1b27", "#2a2434");
  apply(window, second);
  look(second, "after a theme change");

  // Headings are told apart by weight and tone, not by the colour that marks what can be clicked.
  check(titles[0]->font().bold() && titles[0]->property("tone").toString() == QStringLiteral("secondary"),
        "a section title is bold secondary text");
  auto* title = dialog.findChild<QLabel*>(QStringLiteral("shortcutTitle"));
  check(title && title->font().pixelSize() == 16 && title->font().bold(), "the title is 16 px bold");
  check(keycaps[0]->font().pixelSize() == 12 && keycaps[0]->font().bold(), "key caps are 12 px bold");
  // The density reaches the gaps of a dialog that is open, down to the cards already built.
  const auto cards_have = [&cards](int between_columns, int between_rows, int under_title) {
    for (const QFrame* card : cards) {
      const auto* grid = card->findChild<QGridLayout*>();
      if (!grid || grid->horizontalSpacing() != between_columns || grid->verticalSpacing() != between_rows ||
          card->layout()->spacing() != under_title || card->layout()->contentsMargins() != QMargins()) {
        return false;
      }
    }
    return !cards.empty();
  };
  const QLayout* list = cards[0]->parentWidget()->layout();  // the cards, one under the other
  const QLayout* heading = nullptr;                          // the title over its subtitle
  for (const QVBoxLayout* column : dialog.findChildren<QVBoxLayout*>()) {
    if (column->indexOf(title) >= 0) heading = column;
  }
  check(heading != nullptr, "the title sits in a column of its own");
  check(dialog.layout()->contentsMargins() == QMargins(16, 12, 16, 12) && dialog.layout()->spacing() == 10 &&
            cards_have(12, 6, 8) && list->contentsMargins() == QMargins(0, 0, 4, 0) && list->spacing() == 10 &&
            heading && heading->spacing() == 2,
        "at Comfortable the help has the gaps it was drawn with");
  ThemeOptions spacious = second;
  spacious.density = UiDensity::Spacious;
  apply(window, spacious);
  check(dialog.layout()->contentsMargins() == QMargins(24, 18, 24, 18) && dialog.layout()->spacing() == 15,
        "at Spacious the open help's margins are Spacious's");
  check(cards_have(18, 9, 12), "and so are the gaps of the cards already built");
  check(list->contentsMargins() == QMargins(0, 0, 6, 0) && list->spacing() == 15 && heading &&
            heading->spacing() == 3,
        "and those between the cards and under the title");
  apply(window, second);
  check(dialog.layout()->contentsMargins() == QMargins(16, 12, 16, 12) && cards_have(12, 6, 8) &&
            list->spacing() == 10,
        "and back at Comfortable they are as before");
  ThemeOptions large = second;
  large.font_scale = 2.0;
  apply(window, large);
  check(title && title->font().pixelSize() == 32 && keycaps[0]->font().pixelSize() == 24,
        "at 200% the title is 32 px and a key cap 24 px");
  // The cards are rebuilt on every keystroke in the filter; the new ones follow the theme too.
  dialog.set_filter(QStringLiteral("keep"));
  QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);  // the old cards go, as in the app
  QApplication::processEvents();
  std::vector<QLabel*> rebuilt;
  for (QLabel* label : dialog.findChildren<QLabel*>()) {
    if (label->property("keycap").toBool()) rebuilt.push_back(label);
  }
  check(dialog.visible_shortcut_count() == 1 && rebuilt.size() == 1 && rebuilt[0]->font().pixelSize() == 24,
        "a card built after the change has the new sizes");
  ShortcutHelpDialog big("Review", groups, window);
  check(dialog.size() == QSize(720, 540) && big.width() == window->width() * 9 / 10,
        "the help opens at 720 by 540, and wider at 200% (" + std::to_string(big.width()) + ")");
  apply(window, second);
}

}  // namespace

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  qInstallMessageHandler(count_size_warnings);
  QWidget window;
  window.resize(1100, 760);
  window.show();
  test_command_palette(&window);
  test_palette_search_and_ranking(&window);
  test_palette_route_params();
  test_shortcut_help(&window);
  check(g_size_warnings == 0, "neither dialog asked for a size that does not exist");
  std::cout << "shell_dialogs_theme_gui_test: " << (g_checks - g_failures) << "/" << g_checks << " passed\n";
  return g_failures == 0 ? 0 : 1;
}
