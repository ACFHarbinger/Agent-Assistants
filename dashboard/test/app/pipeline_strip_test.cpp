// The job strip on its own, against a canned control server: what its one line says for
// pipeline jobs and workbench runs, when it shows, and what its stop button asks the server.
#include <QApplication>
#include <QElapsedTimer>
#include <QLabel>
#include <QNetworkReply>
#include <QProgressBar>
#include <QPushButton>

#include <iostream>
#include <string>

#include "app/job_list_panel.hpp"
#include "app/pipeline_status_strip.hpp"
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
bool pump_until(Done done, int limit_ms = 5000) {
  QElapsedTimer clock;
  clock.start();
  while (!done() && clock.elapsed() < limit_ms) QApplication::processEvents(QEventLoop::AllEvents, 20);
  return done();
}

const char kPipeline[] = "/jobs/pipeline?limit=20&summary=1";
const char kTwoJobs[] = R"({"jobs":[
  {"id":"extract-abc123","kind":"extract","state":"running","progress":0.42,"status_text":"frame 42/100"},
  {"id":"stitch-def456","kind":"stitch","state":"queued"},
  {"id":"old-done","kind":"crawl","state":"cancelled"}
]})";

void test_what_the_strip_says() {
  PipelineStatusStrip strip;
  int last_count = -1;
  QObject::connect(&strip, &PipelineStatusStrip::jobs_changed, &strip, [&](int n) { last_count = n; });
  check(strip.isHidden(), "the strip is hidden before anything is known");

  strip.apply_pipeline_jobs_json(R"({"jobs":[{"id":"done-1","kind":"stitch","state":"succeeded","progress":1.0}]})");
  check(strip.isHidden() && strip.rows().empty(), "jobs that have ended leave it hidden");
  check(last_count == 0, "and it says no job is in progress");

  strip.apply_pipeline_jobs_json(kTwoJobs);
  check(!strip.isHidden(), "two jobs in progress show the strip");
  check(strip.summary_text() == QStringLiteral("Extract: running 42% · frame 42/100 (+1 more)"),
        "its line is the first job and how many more (" + strip.summary_text().toStdString() + ")");
  check(strip.list_button()->text() == QStringLiteral("2 jobs ▴"), "the list button counts the jobs");
  check(strip.list_button()->accessibleName() == QStringLiteral("2 jobs in progress: show the list"),
        "and says what it does to a screen reader, without the caret");
  check(strip.stop_button()->text() == QStringLiteral("Cancel") && strip.stop_button()->isEnabled(),
        "a pipeline job is cancelled");
  check(strip.stop_button()->accessibleName() == QStringLiteral("Cancel Extract"),
        "the stop button says what it stops to a screen reader");
  auto* bar = strip.findChild<QProgressBar*>(QStringLiteral("pipelineStripProgress"));
  check(bar != nullptr && !bar->isHidden() && bar->value() == 42, "the bar shows 42 of 100");
  check(last_count == 2, "the count went out with the change");

  strip.apply_pipeline_jobs_json(R"({"jobs":[{"id":"stitch-def456","kind":"stitch","state":"queued"}]})");
  check(strip.summary_text() == QStringLiteral("Stitch: queued"), "one job with no percent says its state alone");
  check(strip.list_button()->text() == QStringLiteral("1 job ▴"), "one job is not \"1 jobs\"");
  check(strip.list_button()->accessibleName() == QStringLiteral("1 job in progress: show the list"),
        "nor to a screen reader");
  check(bar != nullptr && bar->isHidden(), "no bar while the progress is not known");

  strip.apply_pipeline_jobs_json(
      R"({"jobs":[{"id":"extract-abc123","kind":"extract","state":"cancelling","progress":0.45}]})");
  check(!strip.stop_button()->isEnabled() && strip.stop_button()->text() == QStringLiteral("Cancelling…"),
        "a job the server is cancelling cannot be cancelled twice");

  // A workbench run alone, then beside a pipeline job that only waits.
  strip.apply_pipeline_jobs_json(R"({"jobs":[]})");
  strip.apply_workbench_runs_json(R"({"runs":[{"id":"wb-1","name":"night sweep","status":"running"}]})");
  check(!strip.isHidden() && strip.summary_text() == QStringLiteral("night sweep: running"),
        "a workbench run shows the strip too (" + strip.summary_text().toStdString() + ")");
  check(strip.stop_button()->text() == QStringLiteral("Stop"), "a run is stopped, not cancelled");
  strip.apply_pipeline_jobs_json(R"({"jobs":[{"id":"stitch-def456","kind":"stitch","state":"queued"}]})");
  check(strip.summary_text() == QStringLiteral("night sweep: running (+1 more)"),
        "what runs comes before what waits (" + strip.summary_text().toStdString() + ")");

  // The review queue is in the list and does not hold the strip open.
  strip.apply_pipeline_jobs_json(R"({"jobs":[]})");
  strip.apply_workbench_runs_json(R"({"runs":[]})");
  strip.apply_generation_jobs_json(R"({"jobs":[{"id":"g1","status":"pending"},{"id":"g2","status":"kept"}]})");
  check(strip.isHidden(), "images waiting for review do not show the strip");
  check(strip.rows().size() == 1 && strip.rows()[0].source == JobSource::kGeneration,
        "but they are a row of the list");
  check(strip.summary_text().isEmpty() && last_count == 0, "and nothing is counted as in progress");
}

void test_long_line() {
  PipelineStatusStrip strip;
  strip.apply_pipeline_jobs_json(R"({"jobs":[{"id":"a","kind":"extract","state":"running"}]})");
  const int narrow = strip.minimumSizeHint().width();
  const std::string longest(600, 'w');
  strip.apply_pipeline_jobs_json(
      R"({"jobs":[{"id":"a","kind":"extract","state":"running","status_text":")" + longest + R"("}]})");
  check(strip.minimumSizeHint().width() == narrow,
        "a long line from the server does not widen what the strip is in (" +
            std::to_string(strip.minimumSizeHint().width()) + " against " + std::to_string(narrow) + ")");
  strip.resize(480, strip.sizeHint().height());
  strip.show();
  QApplication::processEvents();
  auto* line = strip.findChild<QLabel*>(QStringLiteral("pipelineStripSummary"));
  check(line != nullptr && line->text().endsWith(QChar(0x2026)) && line->text().size() < 300,
        "the line is cut short with an ellipsis");
  check(line != nullptr && line->toolTip() == strip.summary_text() && strip.summary_text().size() > 600,
        "and the whole line is its tooltip");
}

void test_stop_asks_the_server() {
  test::FakeControl control;
  ApiClient* api = control.make_client(&control);
  PipelineStatusStrip strip;
  strip.set_api_client(api);

  control.reply(QByteArray("GET ") + kPipeline, 200, kTwoJobs);
  control.reply("POST /jobs/pipeline/extract-abc123/cancel", 200, "{}");
  strip.refresh();
  strip.refresh();
  check(pump_until([&] { return strip.rows().size() == 2; }), "the strip asked the server and has two rows");
  check(pump_until([&] { return api->findChildren<QNetworkReply*>().isEmpty(); }), "every answer arrived");
  check(control.count("GET", kPipeline) == 1, "a second refresh while the first is out asks nothing");
  check(control.count("GET", "/jobs") == 0, "the review queue is not asked for while the list is closed");

  // An answer that is an error is no news: the rows stay.
  control.reply(QByteArray("GET ") + kPipeline, 500, R"({"error":"busy"})");
  strip.refresh();
  check(pump_until([&] { return control.count("GET", kPipeline) == 2; }), "asked again");
  check(pump_until([&] { return api->findChildren<QNetworkReply*>().isEmpty(); }), "and answered");
  check(strip.rows().size() == 2 && !strip.isHidden(), "a failed answer leaves the strip as it was");
  control.reply(QByteArray("GET ") + kPipeline, 200, kTwoJobs);

  const int asked_before = control.count("GET", kPipeline);
  strip.stop_button()->click();
  check(!strip.stop_button()->isEnabled() && strip.stop_button()->text() == QStringLiteral("Cancelling…"),
        "the button shows the stop at once, before the server answers");
  check(pump_until([&] { return control.count("POST", "/jobs/pipeline/extract-abc123/cancel") == 1; }),
        "the server was asked to cancel that job");
  check(pump_until([&] { return control.count("GET", kPipeline) > asked_before; }),
        "and then for the jobs again");
  check(pump_until([&] { return api->findChildren<QNetworkReply*>().isEmpty(); }), "every answer arrived");
  check(!strip.stop_button()->isEnabled(), "the job is still listed, so the stop is still under way");
  check(control.count("POST", "/jobs/pipeline/stitch-def456/cancel") == 0, "the other job was not touched");

  // The job is gone, then one with the same id comes back: it can be stopped again.
  control.reply(QByteArray("GET ") + kPipeline, 200, R"({"jobs":[]})");
  strip.refresh();
  check(pump_until([&] { return strip.rows().empty(); }), "the job ended");
  control.reply(QByteArray("GET ") + kPipeline, 200, kTwoJobs);
  strip.refresh();
  check(pump_until([&] { return strip.rows().size() == 2; }), "a job with that id is listed again");
  check(strip.stop_button()->isEnabled() && strip.stop_button()->text() == QStringLiteral("Cancel"),
        "and its button works: the old stop is not remembered");

  // A stop the server refuses gives the button back.
  control.reply("POST /jobs/pipeline/extract-abc123/cancel", 500, R"({"error":"no"})");
  strip.stop_button()->click();
  check(!strip.stop_button()->isEnabled(), "asked again");
  check(pump_until([&] { return strip.stop_button()->isEnabled(); }), "a refused stop gives the button back");
  check(strip.stop_button()->text() == QStringLiteral("Cancel"), "with its own word on it");

  // A run goes to the workbench's stop.
  control.reply(QByteArray("GET ") + kPipeline, 200, R"({"jobs":[]})");
  control.reply("POST /workbench/runs/wb%201/stop", 200, "{}");
  strip.refresh();
  check(pump_until([&] { return strip.rows().empty(); }), "no pipeline job is left");
  strip.apply_workbench_runs_json(R"({"runs":[{"id":"wb 1","name":"night sweep","status":"running"}]})");
  strip.stop_button()->click();
  check(pump_until([&] { return control.count("POST", "/workbench/runs/wb%201/stop") == 1; }),
        "a run is stopped at the workbench's address, its id encoded");
  check(strip.stop_button()->text() == QStringLiteral("Stopping…"), "and says it is stopping");
  check(pump_until([&] { return api->findChildren<QNetworkReply*>().isEmpty(); }), "every answer arrived");
}

// A strip that is gone when its answer comes back is not called.
void test_answer_after_the_strip_is_gone() {
  test::FakeControl control;
  ApiClient* api = control.make_client(&control);
  control.reply(QByteArray("GET ") + kPipeline, 200, kTwoJobs);
  control.delay(QByteArray("GET ") + kPipeline, 200);
  {
    PipelineStatusStrip strip;
    strip.set_api_client(api);
    strip.refresh();
    check(pump_until([&] { return control.count("GET", kPipeline) == 1; }), "the request went out");
  }
  check(pump_until([&] { return api->findChildren<QNetworkReply*>().isEmpty(); }),
        "the answer came after the strip was destroyed, and nothing was called");
}

}  // namespace

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  test_what_the_strip_says();
  test_long_line();
  test_stop_asks_the_server();
  test_answer_after_the_strip_is_gone();
  if (g_failures != 0) {
    std::cerr << "pipeline_strip_test: " << g_failures << " of " << g_checks << " checks failed\n";
    return 1;
  }
  std::cout << "pipeline_strip_test: " << g_checks << "/" << g_checks << " passed\n";
  return 0;
}
