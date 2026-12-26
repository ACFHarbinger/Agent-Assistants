// The job list in the app's window: the strip is fed by the window's own request for the
// runs, a row's Open goes to the screen, and the Jobs pill's menu is the second way in.
#include <QApplication>
#include <QElapsedTimer>
#include <QMenu>
#include <QNetworkReply>
#include <QPushButton>

#include <clocale>
#include <filesystem>
#include <iostream>
#include <string>
#include <unistd.h>

#include "app/job_list_panel.hpp"
#include "app/main_window.hpp"
#include "app/pipeline_status_strip.hpp"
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

template <typename Done>
bool pump_until(Done done, int limit_ms = 8000) {
  QElapsedTimer clock;
  clock.start();
  while (!done() && clock.elapsed() < limit_ms) QApplication::processEvents(QEventLoop::AllEvents, 20);
  return done();
}

const char kPipeline[] = "/jobs/pipeline?limit=20&summary=1";
const char kJobs[] = R"({"jobs":[
  {"id":"ex-1","kind":"extract","state":"running","progress":0.42,"status_text":"frame 42/100"},
  {"id":"tr-1","kind":"train","state":"queued"}
]})";
const char kRun[] = R"({"runs":[{"id":"wb-1","name":"night sweep","status":"running"}]})";

void test_in_the_window(const std::filesystem::path& root) {
  test::FakeControl control;
  control.reply("GET /health", 200, R"({"service":"ca-control","ok":true})");
  for (const char* target : {"/tasks", "/research/gpu-lock", "/bus/claims", "/ca/reminders/status"}) {
    control.reply(QByteArray("GET ") + target, 200, "{}");
  }
  control.reply("GET /bus/questions", 200, R"({"questions":[]})");
  control.reply("GET /workbench/runs", 200, kRun);
  control.reply(QByteArray("GET ") + kPipeline, 200, kJobs);
  control.reply("GET /jobs", 200, R"({"jobs":[]})");
  ApiClient* api = control.make_client(&control);
  SettingsStore settings(SettingsStore::default_path(root));
  ServerLauncher launcher(root, "127.0.0.1", 18879);
  MainWindow window(api, &settings, &launcher, root.string(), root.string());
  window.resize(1280, 800);
  window.show();
  window.check_control_health();

  PipelineStatusStrip* strip = window.pipeline_strip();
  check(pump_until([&] { return strip->rows().size() == 3; }),
        "online, the strip has the two pipeline jobs and the run (" + std::to_string(strip->rows().size()) + ")");
  check(!strip->isHidden() && strip->list_button()->text() == QStringLiteral("3 jobs ▴"), "and shows");
  check(control.count("GET", "/workbench/runs") >= 1, "the runs came from the window's own request");

  strip->list_button()->click();
  JobListPanel* panel = strip->list_panel();
  check(panel != nullptr && panel->isVisible(), "the list opens in the window");
  if (panel == nullptr) return;
  check(window.active_screen_id() != "jobs" && !strip->review_queue_watched(),
        "the window is on another screen, and the review count keeps its slow pace");
  check(panel->rows().size() >= 2 && panel->rows()[1].id == "wb-1" && panel->open_button(1) != nullptr,
        "the run's row has Open");
  if (panel->open_button(1) != nullptr) panel->open_button(1)->click();
  check(window.active_screen_id() == "jobs",
        "Open on a run goes to the Job Queue (" + window.active_screen_id() + ")");
  check(!panel->isVisible(), "and the list has closed");
  check(strip->review_queue_watched(), "on the Job Queue the strip keeps the review count fresh");
  window.navigate_to("overview");
  check(!strip->review_queue_watched(), "and no longer once another screen is open");
  window.navigate_to("jobs");

  auto* menu = window.findChild<QMenu*>(QStringLiteral("recentJobs"));
  check(menu != nullptr, "the Jobs pill has its menu");
  if (menu == nullptr) return;
  emit menu->aboutToShow();
  QAction* in_progress = nullptr;
  for (QAction* action : menu->actions()) {
    if (action->objectName() == QStringLiteral("jobsInProgressAction")) in_progress = action;
  }
  check(in_progress != nullptr && in_progress->text() == QStringLiteral("Jobs in progress…"),
        "the menu lists the jobs in progress");
  if (in_progress != nullptr) in_progress->trigger();
  check(panel->isVisible(), "and opens the same list");
  check(QRect(window.mapToGlobal(QPoint(0, 0)), window.size()).contains(panel->geometry()),
        "inside the window");
  const QWidget* pill = menu->parentWidget();
  const QPoint pill_corner = pill->mapToGlobal(QPoint(pill->width(), 0));
  check(panel->geometry().right() == pill_corner.x() - 1 && panel->geometry().bottom() < pill_corner.y(),
        "hanging above the Jobs pill, not above the strip's button");
  panel->close();
  pump_until([&] { return api->findChildren<QNetworkReply*>().isEmpty(); }, 3000);
}

}  // namespace

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  std::setlocale(LC_NUMERIC, "C");

  const auto root = std::filesystem::temp_directory_path() / ("ca-job-list-" + std::to_string(::getpid()));
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
  std::filesystem::create_directories(root, ec);
  test_in_the_window(root);
  std::filesystem::remove_all(root, ec);

  std::cout << "job_list_window_gui_test: " << (g_checks - g_failures) << "/" << g_checks << " passed\n";
  return g_failures == 0 ? 0 : 1;
}
