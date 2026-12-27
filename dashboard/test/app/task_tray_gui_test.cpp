// The open-tasks tray drops down from a button in the top bar and lies over the screen. Until
// it has a task to show it covers nothing: also before the first task list has arrived (with
// the server off, none ever does), and whatever the saved setting says.
#include <QApplication>
#include <QHBoxLayout>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWidget>

#include <clocale>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>
#include <unistd.h>

#include "app/main_window.hpp"
#include "app/server_launcher.hpp"
#include "app/task_tray_widget.hpp"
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

// The tray by itself: it keeps its toggle and shows, or the toggle could not be reached. Once
// the toggle is in a bar, the tray shows only with a task to list.
void test_alone() {
  QWidget host;
  auto* rows = new QVBoxLayout(&host);
  auto* bar_widget = new QWidget(&host);
  auto* bar = new QHBoxLayout(bar_widget);
  rows->addWidget(bar_widget);
  rows->addStretch(1);
  auto* tray = new TaskTrayWidget(&host);
  host.resize(800, 600);
  host.show();
  QApplication::processEvents();
  check(tray->panel_shown() && !tray->isHidden(), "a tray that keeps its toggle shows");

  tray->move_header_to(bar);
  check(tray->header_button()->parentWidget() == bar_widget, "the toggle is in the bar it was moved to");
  check(!tray->panel_shown() && tray->isHidden(), "with its toggle in a bar and no task, the tray hides at once");
  tray->set_collapsed(false);
  check(tray->isHidden(), "expanded, it still has nothing to show");
  tray->set_collapsed(true);
  check(tray->isHidden(), "and collapsed again it stays hidden");
}

// The window as it is right after it opens, before any reply from the server.
void test_window(const fs::path& root, std::optional<bool> saved, const std::string& label) {
  std::error_code ec;
  fs::remove_all(root, ec);
  fs::create_directories(root, ec);
  SettingsStore settings(SettingsStore::default_path(root));
  settings.load();
  if (saved) settings.set_bool("ui.task_tray_collapsed", *saved);
  ApiClient api(root);
  ServerLauncher launcher(root, "127.0.0.1", 18879);
  MainWindow window(&api, &settings, &launcher, root.string(), root.string());
  window.resize(1280, 800);
  window.show();
  QApplication::processEvents();

  auto* tray = window.task_tray();
  check(tray != nullptr, label + ": the window has a tray");
  if (!tray) return;
  check(tray->header_button()->parentWidget() != tray, label + ": the tray's button is in the top bar");
  check(tray->row_count() == 0 && !tray->panel_shown(), label + ": with no task list yet, there is nothing to show");
  check(tray->isHidden(), label + ": so the tray is hidden and covers no part of the screen (it is " +
                              std::to_string(tray->width()) + "x" + std::to_string(tray->height()) + ")");
  window.close();
  QApplication::processEvents();
}

}  // namespace

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  std::setlocale(LC_NUMERIC, "C");

  const fs::path root = fs::temp_directory_path() / ("ca-task-tray-" + std::to_string(::getpid()));
  test_alone();
  test_window(root / "fresh", std::nullopt, "a first start");
  test_window(root / "collapsed", true, "saved as collapsed");
  test_window(root / "expanded", false, "saved as expanded");
  std::error_code ec;
  fs::remove_all(root, ec);

  std::cout << "task_tray_gui_test: " << (g_checks - g_failures) << "/" << g_checks << " passed\n";
  return g_failures == 0 ? 0 : 1;
}
