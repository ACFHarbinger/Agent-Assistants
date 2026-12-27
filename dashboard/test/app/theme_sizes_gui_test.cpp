// A widget can ask its window for the theme's sizes (ui/theme/theme_metrics.hpp): the real
// main window hands them out and keeps them current, and a widget outside one gets the
// defaults. A layout set with theme_gaps() keeps the theme's gaps through a change of density.
#include <QApplication>
#include <QEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QMargins>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QWidget>

#include <clocale>
#include <filesystem>
#include <iostream>
#include <string>
#include <unistd.h>

#include "app/main_window.hpp"
#include "app/server_launcher.hpp"
#include "core/settings_store.hpp"
#include "core/theme.hpp"
#include "core/theme_metrics.hpp"
#include "net/api_client.hpp"
#include "support/isolated_settings.hpp"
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

int px(const QWidget* widget, const char* name) { return ui::theme_px(widget, QString::fromLatin1(name)); }

void test_plain_window() {
  QWidget alone;
  check(px(&alone, "fs_body") == 13 && px(&alone, "card_pad") == 14 && px(&alone, "space_md") == 8,
        "a widget outside a themed window gets the default sizes");
  check(px(nullptr, "row_height") == 34, "and so does a painter with no widget at all");

  QWidget window;
  ThemeOptions options;
  options.font_scale = 2.0;
  options.density = UiDensity::Spacious;
  options.corner_radius = 0;
  window.setProperty(ui::kThemeMetricsProperty, ui::theme_metrics_map(options));
  QWidget panel(&window);
  QWidget child(&panel);
  check(px(&child, "fs_body") == 26 && px(&child, "row_height") == 42 && px(&child, "radius_md") == 0,
        "a widget reads the sizes of the window it is in, however deep");
  // In the app a widget's font already has a pixel size, from the stylesheet.
  QFont own = child.font();
  own.setPixelSize(13);
  own.setItalic(true);
  child.setFont(own);
  const QFont caption = ui::theme_font(&child, QStringLiteral("fs_caption"));
  check(caption.pixelSize() == 22 && caption.italic() && caption.family() == own.family(),
        "a painter's caption font is the widget's own at 22 px (200%)");
  for (const auto& name : metric_names()) {
    check(px(&child, name.c_str()) == resolved_metrics(options).at(name), "the window hands out " + name);
  }

  check(g_size_warnings == 0, "no warning so far");
  check(px(&child, "space_medium") == 0 && g_size_warnings == 1, "a misspelt size is 0 and is named in the log");
  check(px(&child, "space_medium") == 0 && g_size_warnings == 1, "once, not on every repaint");
  check(ui::theme_font(&child, QStringLiteral("fs_huge")).pixelSize() == child.font().pixelSize() &&
            g_size_warnings == 2,
        "a misspelt text size leaves the widget's own font alone");
}

// What a theme change is to the widgets of a window: new sizes on the window, then a restyle.
void restyle(QWidget& window, UiDensity density, std::initializer_list<QWidget*> widgets) {
  ThemeOptions options;
  options.density = density;
  window.setProperty(ui::kThemeMetricsProperty, ui::theme_metrics_map(options));
  for (QWidget* widget : widgets) {
    QEvent change(QEvent::StyleChange);
    QApplication::sendEvent(widget, &change);
  }
}

int followers(const QWidget& owner) {
  int count = 0;
  for (const QObject* child : owner.children()) {
    if (child->objectName().startsWith(QStringLiteral("themeG"))) ++count;
  }
  return count;
}

void test_layout_gaps() {
  const int warnings_before = g_size_warnings;
  QWidget window;
  QWidget panel(&window);
  auto* column = new QVBoxLayout(&panel);
  auto* inner = new QVBoxLayout();  // not on a widget yet, as a nested layout is while a screen is built
  column->addLayout(inner);
  auto* grid = new QGridLayout();
  column->addLayout(grid);
  grid->setHorizontalSpacing(1);
  grid->setVerticalSpacing(1);
  inner->setContentsMargins(7, 7, 7, 7);
  inner->setSpacing(7);

  ui::theme_gaps(&panel, column, "space_lg", {"space_xxl", "space_xl"});
  ui::theme_gaps(&panel, inner, "space_xxs");
  ui::theme_grid_gaps(&panel, grid, "space_xl", "space_sm");
  ui::theme_gaps(&panel, grid, nullptr, {"space_xs"});  // a grid's margins, beside its two gaps
  check(column->spacing() == 10 && column->contentsMargins() == QMargins(16, 12, 16, 12),
        "a layout gets its spacing, and two margin names are (left and right, top and bottom)");
  check(inner->spacing() == 2 && inner->contentsMargins() == QMargins(7, 7, 7, 7),
        "with no margin names the margins stay as they were");
  check(grid->horizontalSpacing() == 12 && grid->verticalSpacing() == 6 &&
            grid->contentsMargins() == QMargins(4, 4, 4, 4),
        "a grid's columns and rows are set apart separately, and its margins beside them");
  check(followers(panel) == 4, "one follower per layout, and one more for the grid's margins");

  restyle(window, UiDensity::Compact, {&panel});
  check(column->spacing() == 5 && column->contentsMargins() == QMargins(8, 6, 8, 6) && inner->spacing() == 1 &&
            grid->horizontalSpacing() == 6 && grid->verticalSpacing() == 3 &&
            grid->contentsMargins() == QMargins(2, 2, 2, 2),
        "a change to Compact moves every gap of an open screen");
  restyle(window, UiDensity::Spacious, {&panel});
  check(column->spacing() == 15 && column->contentsMargins() == QMargins(24, 18, 24, 18) &&
            inner->spacing() == 3 && grid->horizontalSpacing() == 18 && grid->verticalSpacing() == 9,
        "and one to Spacious");

  // One name is all four sides, four are left, top, right, bottom, and "0" is no margin.
  ui::theme_gaps(&panel, inner, nullptr, {"space_md"});
  check(inner->contentsMargins() == QMargins(12, 12, 12, 12) && inner->spacing() == 3,
        "one margin name is all four sides, and no spacing name leaves the spacing alone");
  ui::theme_gaps(&panel, inner, "space_sm", {"0", "space_xs", "space_lg", "0"});
  check(inner->contentsMargins() == QMargins(0, 6, 15, 0) && inner->spacing() == 9,
        "four names are left, top, right and bottom, and \"0\" is none");
  check(followers(panel) == 4, "setting a layout again replaces what it follows");
  restyle(window, UiDensity::Comfortable, {&panel});
  check(inner->contentsMargins() == QMargins(0, 4, 10, 0) && inner->spacing() == 6,
        "and the theme change applies the last setting only");

  check(g_size_warnings == warnings_before, "nothing was misspelt so far");
  inner->setContentsMargins(1, 2, 3, 4);
  ui::theme_gaps(&panel, inner, "space_md", {"space_md", "space_md", "space_md"});
  check(inner->contentsMargins() == QMargins(1, 2, 3, 4) && inner->spacing() == 8 &&
            g_size_warnings == warnings_before + 1,
        "three margin names are refused and named in the log: the margins stay, the spacing is set");

  // A layout that goes away takes its follower with it, and a later theme change is harmless.
  delete column->takeAt(column->indexOf(grid));
  delete column->takeAt(column->indexOf(inner));
  restyle(window, UiDensity::Compact, {&panel});
  check(column->spacing() == 5, "a theme change after two layouts were deleted still moves the third");
  QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  check(followers(panel) == 1, "the deleted layouts' followers are gone");
}

// A row that counts how often Qt is told to measure it again.
class CountedRow : public QHBoxLayout {
 public:
  void invalidate() override {
    ++times;
    QHBoxLayout::invalidate();
  }
  int times = 0;
};

// A theme change that leaves the gaps alone leaves the layout alone. Setting a gap to what it was
// has Qt measure the row again, and that moved the screens around pages that were not shown.
void test_an_unchanged_gap_is_not_set_again() {
  QWidget window;
  auto* outer = new QVBoxLayout(&window);
  auto* row = new CountedRow();
  outer->addLayout(row);
  ui::theme_gaps(&window, row, "space_sm", {"space_md"});
  restyle(window, UiDensity::Comfortable, {&window});
  row->times = 0;
  restyle(window, UiDensity::Comfortable, {&window});
  check(row->times == 0, "the same density measures nothing again (" + std::to_string(row->times) + ")");
  restyle(window, UiDensity::Spacious, {&window});
  check(row->times > 0 && row->spacing() == 9 && row->contentsMargins() == QMargins(12, 12, 12, 12),
        "another density does, and sets the gaps");
}

// Most screens are built first and put in the window afterwards. Their gaps must be the
// window's once they are in it, with no theme change in between.
void test_gaps_of_a_screen_built_first() {
  ThemeOptions compact;
  compact.density = UiDensity::Compact;
  QWidget window;
  window.setProperty(ui::kThemeMetricsProperty, ui::theme_metrics_map(compact));
  window.setStyleSheet(QString::fromStdString(stylesheet_for_theme(compact)));
  auto* stack = new QStackedWidget(&window);

  auto* screen = new QWidget();  // no window yet
  auto* outer = new QVBoxLayout(screen);
  auto* panel = new QWidget(screen);
  outer->addWidget(panel);
  auto* inner = new QVBoxLayout(panel);
  ui::theme_gaps(screen, outer, "space_lg", {"space_xxl"});
  ui::theme_gaps(panel, inner, "space_md");
  check(outer->spacing() == 10 && outer->contentsMargins() == QMargins(16, 16, 16, 16) && inner->spacing() == 8,
        "a screen built outside a window has the default gaps");
  stack->addWidget(screen);
  QApplication::processEvents();
  check(outer->spacing() == 5 && outer->contentsMargins() == QMargins(8, 8, 8, 8),
        "put in a Compact window, its layout has Compact's gaps (" + std::to_string(outer->spacing()) + ")");
  check(inner->spacing() == 4,
        "and so has the layout of a panel inside it (" + std::to_string(inner->spacing()) + ")");
}

void test_main_window(MainWindow& window) {
  QWidget* inside = window.centralWidget();
  check(inside != nullptr, "the window has a central widget");
  ThemeOptions options = window.current_theme_options();
  options.font_scale = 1.0;
  options.density = UiDensity::Comfortable;
  options.corner_radius = -1;
  window.apply_theme_options(options, false);
  check(px(inside, "fs_body") == 13 && px(inside, "row_height") == 34 && px(inside, "radius_md") == 8,
        "the main window hands out the sizes of its options");
  window.set_font_scale(1.5, false);
  check(px(inside, "fs_body") == 20 && px(inside, "fs_display") == 33 && px(inside, "row_height") == 34,
        "a new text scale reaches them, and only the text sizes");
  options.font_scale = 1.0;
  options.density = UiDensity::Compact;
  options.corner_radius = 12;
  window.apply_theme_options(options, false);
  check(px(inside, "row_height") == 26 && px(inside, "btn_pad_h") == 9 && px(inside, "radius_md") == 12 &&
            px(inside, "radius_sm") == 10 && px(inside, "fs_body") == 13,
        "and so do a new density and corner");
  window.apply_theme("parchment", false);
  check(px(inside, "row_height") == 26 && px(inside, "radius_md") == 12,
        "a change of theme keeps the density and corner");
}

}  // namespace

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  std::setlocale(LC_NUMERIC, "C");
  qInstallMessageHandler(count_size_warnings);
  test_plain_window();
  test_layout_gaps();
  test_gaps_of_a_screen_built_first();
  test_an_unchanged_gap_is_not_set_again();

  const auto root = std::filesystem::temp_directory_path() / ("ca-theme-sizes-" + std::to_string(::getpid()));
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
  std::filesystem::create_directories(root, ec);
  {
    SettingsStore settings(SettingsStore::default_path(root));
    ApiClient api(root);
    ServerLauncher launcher(root, "127.0.0.1", 18879);
    MainWindow window(&api, &settings, &launcher, root.string(), root.string());
    QApplication::processEvents();
    test_main_window(window);
  }
  std::filesystem::remove_all(root, ec);
  std::cout << "theme_sizes_gui_test: " << (g_checks - g_failures) << "/" << g_checks << " passed\n";
  return g_failures == 0 ? 0 : 1;
}
