// The gaps of every screen follow the density. The whole window is opened, one screen after
// another, and each live layout, space, list and label margin is read at Comfortable, Compact and
// Spacious: a gap must be what the density makes of its Comfortable value, whoever set it
// (theme_gaps(), or the style for a layout nobody gave gaps). A gap written as a number stays
// where it was, and is named here with the screen and the widget it is in. Then each screen is
// looked at with the widest gaps, for controls that no longer have room.
//
// There is no server and no data here, so dialogs, and rows and cards that need data, are not
// seen. The rows measured by hand have their own checks (support/density_round.hpp), and
// tools/style_literals.py counts gaps written as numbers in the source.
#include <QAbstractButton>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QBoxLayout>
#include <QComboBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMargins>
#include <QPointer>
#include <QStyleFactory>
#include <QVBoxLayout>
#include <QWidget>

#include <clocale>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <unistd.h>
#include <vector>

#include "app/main_window.hpp"
#include "app/server_launcher.hpp"
#include "core/settings_store.hpp"
#include "core/theme.hpp"
#include "core/theme_metrics.hpp"
#include "net/api_client.hpp"
#include "screens/extract/player/flow_layout.hpp"
#include "support/isolated_settings.hpp"
#include "ui/theme/density_style.hpp"
#include "ui/theme/theme_metrics.hpp"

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

constexpr UiDensity kOthers[] = {UiDensity::Compact, UiDensity::Spacious};

void set_density(QWidget& window, UiDensity density) {
  ThemeOptions options;
  options.density = density;
  window.setProperty(ui::kThemeMetricsProperty, ui::theme_metrics_map(options));
  window.setStyleSheet(QString::fromStdString(stylesheet_for_theme(options)));
  QApplication::processEvents();
}

// The gaps of one layout, in a fixed order: across, down, left, top, right, bottom, and then the
// width and height of each space between its items.
constexpr size_t kOwnGaps = 6;
std::vector<int> gaps_of(const QLayout* layout) {
  int across = layout->spacing();
  int down = across;
  if (const auto* grid = qobject_cast<const QGridLayout*>(layout)) {
    across = grid->horizontalSpacing();
    down = grid->verticalSpacing();
  } else if (const auto* form = qobject_cast<const QFormLayout*>(layout)) {
    across = form->horizontalSpacing();
    down = form->verticalSpacing();
  }
  if (const auto* flow = dynamic_cast<const extract::FlowLayout*>(layout)) {
    across = flow->gap_across();
    down = flow->gap_down();
  }
  const QMargins m = layout->contentsMargins();
  // The slots of the research queue start under its values: a column of titles, which is not a gap,
  // and then one (kQueueTitleWidth in research_insights_panels.cpp).
  const int titles = layout->objectName() == "queueSlotsUnderValues" ? 90 : 0;
  std::vector<int> out{across, down, m.left() - titles, m.top(), m.right(), m.bottom()};
  for (int i = 0; i < layout->count(); ++i) {
    if (const QSpacerItem* space = layout->itemAt(i)->spacerItem()) {
      out.push_back(space->sizeHint().width());
      out.push_back(space->sizeHint().height());
    }
  }
  return out;
}

// The gap a widget keeps itself: around a list's items, or a label's text.
int own_gap(const QWidget* widget) {
  if (const auto* list = qobject_cast<const QListView*>(widget)) return list->spacing();
  if (const auto* label = qobject_cast<const QLabel*>(widget)) return label->margin();
  return 0;
}

std::string numbers(const std::vector<int>& values) {
  std::string out;
  for (const int v : values) out += (out.empty() ? "" : " ") + std::to_string(v);
  return out;
}

// A layout nobody gave gaps, in a window of its own.
void test_a_layout_with_nothing_set(const QString& style_name) {
  const std::unique_ptr<QStyle> plain(QStyleFactory::create(style_name));
  check(plain != nullptr, "the application's own style can be made again to compare with");
  if (!plain) return;
  QWidget window;
  auto* outer = new QVBoxLayout(&window);
  auto* panel = new QWidget(&window);
  outer->addWidget(panel);
  auto* grid = new QGridLayout(panel);
  auto* row = new QHBoxLayout();
  grid->addLayout(row, 0, 0);
  row->addWidget(new QWidget(panel));
  row->addWidget(new QWidget(panel));
  window.resize(400, 300);
  window.show();

  set_density(window, UiDensity::Comfortable);
  const std::vector<int> window_gaps = gaps_of(outer);
  const std::vector<int> panel_gaps = gaps_of(grid);
  check(window_gaps[2] == plain->pixelMetric(QStyle::PM_LayoutLeftMargin, nullptr, &window) &&
            panel_gaps[2] == plain->pixelMetric(QStyle::PM_LayoutLeftMargin, nullptr, panel) &&
            panel_gaps[0] == plain->pixelMetric(QStyle::PM_LayoutHorizontalSpacing, nullptr, panel),
        "at Comfortable a layout has the gaps of the application's own style (" + numbers(panel_gaps) + ")");
  check(panel_gaps[0] > 0 && panel_gaps[2] > 0, "which are not nothing");

  for (const UiDensity density : kOthers) {
    set_density(window, density);
    const int percent = gap_percent(density);
    for (size_t i = 0; i < panel_gaps.size(); ++i) {
      check(gaps_of(grid)[i] == density_gap(panel_gaps[i], percent) &&
                gaps_of(outer)[i] == density_gap(window_gaps[i], percent),
            "gap " + std::to_string(i) + " follows to " + density_id(density) + " (" + numbers(gaps_of(grid)) + ")");
    }
    // What is on the screen, not only what the layout answers: the panel's place in the window
    // and the place of the row's second widget.
    check(panel->x() == density_gap(window_gaps[2], percent) && panel->y() == density_gap(window_gaps[3], percent),
          "the panel moved with it at " + density_id(density) + " (" + std::to_string(panel->x()) + ")");
    const QRect first = row->itemAt(0)->geometry();
    const QRect second = row->itemAt(1)->geometry();
    check(second.left() - first.right() - 1 == density_gap(panel_gaps[0], percent),
          "and so did a row inside the panel's grid (" + std::to_string(second.left() - first.right() - 1) + ")");
  }

  // Built first and put in the window afterwards, as most screens are.
  set_density(window, UiDensity::Compact);
  auto* late = new QWidget();
  auto* column = new QVBoxLayout(late);
  check(gaps_of(column)[2] == window_gaps[2], "outside a window it has the style's own");
  outer->addWidget(late);
  QApplication::processEvents();
  check(gaps_of(column) == gaps_of(grid), "and the window's density once it is in it (" + numbers(gaps_of(column)) + ")");
}

void test_one_space_and_a_list() {
  QWidget window;
  auto* row = new QHBoxLayout(&window);
  row->addWidget(new QWidget(&window));
  ui::theme_add_space(&window, row, "space_xl");
  ui::theme_add_space(&window, row, "5");
  auto* list = new QListView(&window);
  ui::theme_list_gap(list, "3");
  auto* column = new QVBoxLayout();
  row->addLayout(column);
  ui::theme_add_space(&window, column, "space_md");
  auto* label = new QLabel(&window);
  ui::theme_label_margin(label, "space_md");
  auto* flow = new extract::FlowLayout(nullptr, 6, 4);
  column->addLayout(flow);
  ui::theme_flow_gaps(&window, flow, "space_sm", "space_xs");
  const auto wide = [row](int index) { return row->itemAt(index)->sizeHint().width(); };
  set_density(window, UiDensity::Comfortable);
  check(wide(1) == 12 && wide(2) == 5 && list->spacing() == 3 && column->itemAt(0)->sizeHint() == QSize(0, 8),
        "a space by name, by number, in a list and in a column");
  check(label->margin() == 8 && flow->gap_across() == 6 && flow->gap_down() == 4, "a label and a wrapping row");
  set_density(window, UiDensity::Compact);
  check(label->margin() == 4 && flow->gap_across() == 3 && flow->gap_down() == 2, "both at Compact");
  check(wide(1) == 6 && wide(2) == 3 && list->spacing() == 2 && column->itemAt(0)->sizeHint() == QSize(0, 4),
        "all four at Compact");
  delete row->takeAt(1);
  set_density(window, UiDensity::Spacious);
  check(wide(1) == 8 && list->spacing() == 5, "one that was taken out is left alone, and the others follow");
}

// Where a layout is, for a person who has to find it: its widgets from the outside in.
std::string place(const QLayout* layout, const QWidget* window) {
  std::string out;
  for (const QWidget* w = layout->parentWidget(); w && w != window; w = w->parentWidget()) {
    const std::string name = w->objectName().toStdString();
    if (name.rfind("qt_", 0) == 0) continue;
    out = std::string(w->metaObject()->className()) + (name.empty() ? "" : "#" + name) + (out.empty() ? "" : " > ") + out;
  }
  const auto at = out.rfind("rp::dashboard::");
  return at == std::string::npos ? out : out.substr(at);
}

struct Seen {
  QPointer<QLayout> layout;
  std::vector<int> comfortable;
  std::string where;
};

struct SeenWidget {
  QPointer<QWidget> widget;
  int comfortable;
  std::string where;
};

bool is_control(const QWidget* w) {
  const auto* label = qobject_cast<const QLabel*>(w);
  return (label && !label->text().isEmpty()) || qobject_cast<const QAbstractButton*>(w) || qobject_cast<const QComboBox*>(w) ||
         qobject_cast<const QAbstractSpinBox*>(w) || qobject_cast<const QLineEdit*>(w);
}

// Wider gaps and larger text make rows wrap. Where nothing gives them the height for it, they end
// up over each other or below the widget they are on (ui/frame/content_height.hpp).
void test_no_control_lies_over_another(MainWindow& window, const std::vector<std::string>& screens) {
  std::set<std::string> wrong;
  for (const double text : {1.0, 2.0}) {
    ThemeOptions options = window.current_theme_options();
    options.density = UiDensity::Spacious;
    options.font_scale = text;
    window.apply_theme_options(options, false);
    for (const std::string& id : screens) {
      window.navigate_to(id);
      for (int i = 0; i < 4; ++i) QApplication::processEvents();
      for (const QWidget* parent : window.findChildren<QWidget*>()) {
        if (!parent->isVisible() || !parent->layout()) continue;
        QList<const QWidget*> controls;
        for (const QWidget* child : parent->findChildren<QWidget*>(Qt::FindDirectChildrenOnly))
          if (child->isVisible() && !child->isWindow() && is_control(child)) controls << child;
        for (qsizetype i = 0; i < controls.size(); ++i) {
          const std::string where = id + (text > 1 ? " at 200%: " : ": ") + place(parent->layout(), &window) + ": " +
                                    controls[i]->metaObject()->className() + " " + controls[i]->objectName().toStdString();
          if (controls[i]->geometry().bottom() > parent->rect().bottom() + 1) wrong.insert(where + " is below it");
          for (qsizetype j = 0; j < i; ++j) {
            const QRect both = controls[i]->geometry() & controls[j]->geometry();
            if (both.width() > 1 && both.height() > 1) wrong.insert(where + " lies over a " + controls[j]->metaObject()->className());
          }
        }
      }
    }
  }
  for (const std::string& where : wrong) std::cerr << "  " << where << "\n";
  check(wrong.empty(), "no control lies over another at Spacious (" + std::to_string(wrong.size()) + " do)");
}

// Qt's own arrangers: pages one behind the other, a main window's and a tool bar's.
const std::set<std::string> kQtsOwn = {"QStackedLayout", "QMainWindowLayout", "QToolBarLayout"};

void test_every_screen(MainWindow& window, const QString& desktop_style) {
  window.resize(1280, 800);
  window.show();
  ThemeOptions options = window.current_theme_options();
  options.density = UiDensity::Comfortable;
  options.font_scale = 1.0;
  window.apply_theme_options(options, false);

  QApplication::setStyle(desktop_style);  // as a desktop does when its own style changes
  check(!ui::has_density_style(), "another style for the application takes the density's away");
  QApplication::processEvents();
  check(ui::has_density_style(), "and the window puts it back");

  std::vector<std::string> screens;
  std::set<std::string> listed;
  for (const auto& entry : window.collect_palette_entries()) {
    if (entry.kind != PaletteKind::ScreenJump || entry.screen_id.empty()) continue;
    if (listed.insert(entry.screen_id).second) screens.push_back(entry.screen_id);
  }
  std::map<const QLayout*, std::string> screen_of;
  int opened = 0;
  for (const std::string& id : screens) {
    if (window.navigate_to(id)) ++opened;
    QApplication::processEvents();
    for (const QLayout* layout : window.findChildren<QLayout*>()) screen_of.emplace(layout, id);
  }
  check(screens.size() > 40 && opened == static_cast<int>(screens.size()),
        "every screen opens (" + std::to_string(opened) + " of " + std::to_string(screens.size()) + ")");

  std::vector<Seen> layouts;
  std::set<std::string> unknown;
  for (QLayout* layout : window.findChildren<QLayout*>()) {
    const QByteArray kind = layout->metaObject()->className();
    if (layout->parentWidget() && layout->parentWidget()->inherits("QComboBoxPrivateContainer")) continue;  // Qt's popup
    const bool wraps = dynamic_cast<extract::FlowLayout*>(layout) != nullptr;
    if (!wraps && kind != "QBoxLayout" && kind != "QVBoxLayout" && kind != "QHBoxLayout" && kind != "QGridLayout" && kind != "QFormLayout") {
      if (!kQtsOwn.count(kind.toStdString()))
        unknown.insert(kind.toStdString() + " in " + screen_of[layout] + ": " + place(layout, &window));
      continue;
    }
    layouts.push_back({layout, gaps_of(layout), screen_of[layout] + ": " + place(layout, &window)});
  }
  for (const std::string& layout : unknown) std::cerr << "  cannot read the gaps of a " << layout << "\n";
  check(unknown.empty(), "every kind of layout is one this can read");
  std::vector<SeenWidget> widgets;
  for (QWidget* widget : window.findChildren<QWidget*>()) {
    if (own_gap(widget) > 0)
      widgets.push_back({widget, own_gap(widget), widget->metaObject()->className() + (" " + widget->objectName().toStdString())});
  }
  check(layouts.size() > 600, "with their layouts (" + std::to_string(layouts.size()) + ")");

  std::map<std::string, int> fixed;
  int followed = 0;
  for (const UiDensity density : kOthers) {
    options.density = density;
    window.apply_theme_options(options, false);
    QApplication::processEvents();
    for (const Seen& seen : layouts) {
      if (!seen.layout) continue;  // rebuilt for the new theme
      std::vector<int> now = gaps_of(seen.layout);
      std::vector<int> want;
      for (const int px : seen.comfortable) want.push_back(density_gap(px, gap_percent(density)));
      if (now.size() != want.size()) {  // filled again since, with other spaces
        now.resize(kOwnGaps);
        want.resize(kOwnGaps);
      }
      if (now == want) {
        ++followed;
      } else {
        ++fixed[seen.where + " [" + numbers(seen.comfortable) + "]"];
      }
    }
    for (const SeenWidget& seen : widgets) {
      if (seen.widget && own_gap(seen.widget) != density_gap(seen.comfortable, gap_percent(density))) {
        ++fixed["a widget: " + seen.where + " [" + std::to_string(seen.comfortable) + "]"];
      }
    }
  }
  for (const auto& [where, times] : fixed) std::cerr << "  fixed gap in " << where << "\n";
  check(fixed.empty(), std::to_string(fixed.size()) + " layouts keep a gap that does not follow the density");
  check(followed > 1200, "the others do (" + std::to_string(followed) + " readings)");

  options.density = UiDensity::Comfortable;
  window.apply_theme_options(options, false);
  QApplication::processEvents();
  int moved = 0;
  for (const Seen& seen : layouts) moved += seen.layout && gaps_of(seen.layout) != seen.comfortable;
  check(moved == 0, "and back at Comfortable every gap is what it was (" + std::to_string(moved) + " are not)");
  test_no_control_lies_over_another(window, screens);
}

}  // namespace

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  std::setlocale(LC_NUMERIC, "C");
  const QString before = QApplication::style()->name();
  ui::install_density_style();
  const QStyle* installed = QApplication::style();
  ui::install_density_style();
  check(QApplication::style() == installed, "installing it twice leaves one");
  std::cout << "style: " << before.toStdString() << "\n";

  test_a_layout_with_nothing_set(before);
  test_one_space_and_a_list();

  const auto root = std::filesystem::temp_directory_path() / ("ca-density-gaps-" + std::to_string(::getpid()));
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
  std::filesystem::create_directories(root, ec);
  {
    SettingsStore settings(SettingsStore::default_path(root));
    ApiClient api(root);
    ServerLauncher launcher(root, "127.0.0.1", 18879);
    MainWindow window(&api, &settings, &launcher, root.string(), root.string());
    test_every_screen(window, before);
  }
  std::filesystem::remove_all(root, ec);
  std::cout << "density_gaps_gui_test: " << (g_checks - g_failures) << "/" << g_checks << " passed\n";
  return g_failures == 0 ? 0 : 1;
}
