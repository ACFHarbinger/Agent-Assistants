// A widget can ask its window for the theme's sizes (ui/theme/theme_metrics.hpp): the real
// main window hands them out and keeps them current, and a widget outside one gets the
// defaults.
#include <QApplication>
#include <QWidget>

#include <clocale>
#include <filesystem>
#include <iostream>
#include <string>
#include <unistd.h>

#include "app/main_window.hpp"
#include "app/server_launcher.hpp"
#include "core/settings_store.hpp"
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
  if (message.contains(QStringLiteral("theme_px"))) ++g_size_warnings;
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
