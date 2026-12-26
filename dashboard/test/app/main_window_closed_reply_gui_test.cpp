// One API client serves every window, and the window is destroyed and rebuilt when the
// account changes. A reply to one of the window's own requests (health, the status pills,
// the unread tasks, the reminders switch) that comes back after the window is gone must
// find nobody to call. The server here answers every request late, so each callback would
// go on to draw; freed memory is overwritten so that a call into it crashes every time.
#include <QApplication>
#include <QElapsedTimer>
#include <QNetworkReply>
#include <QPushButton>

#include <clocale>
#include <filesystem>
#include <iostream>
#include <string>
#include <unistd.h>

#ifdef __GLIBC__
#include <malloc.h>
#endif

#include "app/main_window.hpp"
#include "app/server_launcher.hpp"
#include "core/settings_store.hpp"
#include "net/api_client.hpp"
#include "screens/ca_tasks/fake_control.hpp"
#include "support/isolated_settings.hpp"

namespace {

using namespace rp::dashboard;

int g_checks = 0;
int g_failures = 0;

void check(bool cond, const std::string& msg) {
  ++g_checks;
  if (!cond) {
    ++g_failures;
    std::cerr << "FAIL: " << msg << "\n";
  }
}

bool waiting(const ApiClient& api) {
  for (const auto* reply : api.findChildren<QNetworkReply*>()) {
    if (reply->isRunning()) return true;
  }
  return false;
}

template <typename Done>
bool pump_until(Done done, int limit_ms = 10000) {
  QElapsedTimer clock;
  clock.start();
  while (!done() && clock.elapsed() < limit_ms) QApplication::processEvents(QEventLoop::AllEvents, 20);
  return done();
}

// What the window asks once the server says it is online.
const char* const kStatusTargets[] = {
    "/tasks", "/research/gpu-lock", "/workbench/runs", "/bus/claims", "/bus/questions", "/ca/reminders/status",
};

constexpr int kLate = 400;  // ms a held reply waits: long after the window is gone

struct Shell {
  explicit Shell(const std::filesystem::path& root)
      : settings(SettingsStore::default_path(root)), launcher(root, "127.0.0.1", 18879) {
    control.reply("GET /health", 200, R"({"service":"ca-control","ok":true})");
    for (const char* target : kStatusTargets) control.reply(QByteArray("GET ") + target, 200, "{}");
    // An answer the window reads to the end: without the list it stops before it draws.
    control.reply("GET /bus/questions", 200, R"({"questions":[]})");
    control.reply("POST /ca/reminders/enabled", 200, "{}");
    api = control.make_client(&control);
    window = new MainWindow(api, &settings, &launcher, root.string(), root.string());
  }

  ~Shell() { delete window; }
  Shell(const Shell&) = delete;
  Shell& operator=(const Shell&) = delete;

  // Destroy the window, then let every reply that is still on its way arrive.
  void close_and_drain(const std::string& what) {
    check(waiting(*api), what + ": a request is on its way when the window closes");
    delete window;
    window = nullptr;
    check(pump_until([this] { return !waiting(*api); }), what + ": every reply arrived after the window closed");
    QApplication::processEvents();
  }

  test::FakeControl control;
  SettingsStore settings;
  ServerLauncher launcher;
  ApiClient* api = nullptr;
  MainWindow* window = nullptr;
};

void test_health_reply(const std::filesystem::path& root) {
  Shell shell(root);
  shell.control.delay("GET /health", kLate);
  shell.window->check_control_health();
  check(pump_until([&] { return shell.control.count("GET", "/health") >= 1; }), "the window asked for health");
  shell.close_and_drain("health");
}

void test_status_replies(const std::filesystem::path& root) {
  Shell shell(root);
  for (const char* target : kStatusTargets) shell.control.delay(QByteArray("GET ") + target, kLate);
  shell.window->check_control_health();
  const auto all_asked = [&] {
    for (const char* target : kStatusTargets) {
      if (shell.control.count("GET", target) == 0) return false;
    }
    return true;
  };
  check(pump_until(all_asked), "the window asked for every status once the server was online");
  for (const char* target : kStatusTargets) {
    check(shell.control.count("GET", target) >= 1, std::string("asked for ") + target);
  }
  shell.close_and_drain("status");
}

void test_reminders_switch(const std::filesystem::path& root) {
  Shell shell(root);
  shell.window->check_control_health();
  check(pump_until([&] { return shell.window->is_control_online() && !waiting(*shell.api); }),
        "the window is online and has its first answers");
  shell.control.delay("POST /ca/reminders/enabled", kLate);
  QPushButton* pill = nullptr;
  for (auto* button : shell.window->findChildren<QPushButton*>(QStringLiteral("statusPill"))) {
    if (button->text().startsWith(QStringLiteral("Reminders"))) pill = button;  // its tooltip follows the server
  }
  check(pill != nullptr, "the reminders pill is there");
  if (pill) pill->click();
  check(pump_until([&] { return shell.control.count("POST", "/ca/reminders/enabled") >= 1; }),
        "the pill asked the server to switch reminders");
  shell.close_and_drain("reminders");
}

}  // namespace

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
#ifdef __GLIBC__
  // Fill freed memory with ones, so that a callback into a destroyed window crashes instead of
  // sometimes reading what happens to be left there. Bytes of 0x01, not any pattern: its flags
  // then read as plainly true and its pointers as nowhere, so "online, and here is the client"
  // goes on to use the client. (With 0xA5 a flag is true and its negation is true as well, and
  // the callback left by its first early return.)
  mallopt(M_PERTURB, 0x01);
#endif
  QApplication app(argc, argv);
  std::setlocale(LC_NUMERIC, "C");

  const auto root = std::filesystem::temp_directory_path() / ("ca-closed-window-" + std::to_string(::getpid()));
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
  std::filesystem::create_directories(root, ec);

  test_health_reply(root);
  test_status_replies(root);
  test_reminders_switch(root);

  std::filesystem::remove_all(root, ec);
  std::cout << "main_window_closed_reply_gui_test: " << (g_checks - g_failures) << "/" << g_checks << " passed\n";
  return g_failures == 0 ? 0 : 1;
}
