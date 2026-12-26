// The list behind the job strip (core/job_list.hpp): which jobs and runs get a row, what a
// row says, how it is stopped and which screen it opens, the order of the list and the
// strip's one line.
#include <iostream>
#include <string>
#include <vector>

#include "core/job_list.hpp"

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

std::string ids(const std::vector<JobListRow>& rows) {
  std::string out;
  for (const auto& row : rows) out += (out.empty() ? "" : " ") + (row.id.empty() ? std::string("-") : row.id);
  return out;
}

void test_pipeline_rows() {
  const auto rows = pipeline_job_rows(R"({"jobs":[
      {"id":"aa11","kind":"extract","state":"Running","progress":0.42,"status_text":"frame 42/100"},
      {"id":"bb22","kind":"stitch","state":"queued","progress":-1},
      {"id":"cc33","kind":"crawl","state":"cancelling","progress":7},
      {"id":"dd44","kind":"frames"},
      {"id":"ee55","kind":"train","state":"running","progress":"half"},
      {"id":"ff66","state":"running"},
      {"id":"gg77","kind":"crawl","state":""},
      {"id":"x1","kind":"crawl","state":"succeeded"}, {"id":"x2","kind":"crawl","state":"FAILED"},
      {"id":"x3","kind":"crawl","state":"cancelled"}, {"id":"x4","kind":"crawl","state":"canceled"},
      {"id":"x5","kind":"crawl","state":"interrupted"}, {"id":"x6","kind":"crawl","state":"done"},
      {"kind":"crawl","state":"running"}, {"id":"","kind":"crawl","state":"running"}, 7, "text"
  ]})");
  check(ids(rows) == "aa11 bb22 cc33 dd44 ee55 ff66 gg77",
        "jobs that have not ended get a row, in the server's order (" + ids(rows) + ")");
  if (rows.size() != 7) return;

  const JobListRow& extract = rows[0];
  check(extract.source == JobSource::kPipeline, "a pipeline job says it is one");
  check(extract.title == "Extract", "the title is the kind with a capital (" + extract.title + ")");
  check(extract.state == "running", "the state is in lower case (" + extract.state + ")");
  check(extract.progress > 0.419 && extract.progress < 0.421, "progress is kept");
  check(extract.detail == "frame 42/100", "the server's status line is the detail");
  check(extract.screen == "extract", "an extract job opens Extract");
  check(extract.stop_path == "/jobs/pipeline/aa11/cancel" && extract.stop_label == "Cancel",
        "a pipeline job is cancelled (" + extract.stop_path + ", " + extract.stop_label + ")");
  check(!extract.stopping, "a running job is not being stopped");

  check(rows[1].progress < 0.0 && rows[3].progress < 0.0, "progress below zero or absent is unknown, not 0%");
  check(rows[1].screen == "stitch" && rows[1].title == "Stitch", "a stitch job opens Stitch");
  check(rows[2].stopping && rows[2].state == "cancelling", "a job being cancelled says so");
  check(rows[2].progress == 1.0, "progress above one is one");
  check(rows[2].screen == "crawl", "a crawl job opens Crawl");
  check(rows[3].state == "queued" && rows[6].state == "queued", "a job with no state, or an empty one, waits");
  check(rows[3].screen == "extract" && rows[3].title == "Frames", "the older name for extract opens Extract too");
  check(rows[4].progress < 0.0, "progress that is not a number is unknown");
  check(rows[4].screen.empty() && rows[4].title == "Train", "a kind with no screen of its own opens none");
  check(rows[5].title == "Pipeline job" && rows[5].screen.empty(), "a job with no kind still has a title");

  check(ids(pipeline_job_rows(R"([{"id":"aa11","kind":"crawl","state":"running"}])")) == "aa11",
        "a bare list is read too");
  check(pipeline_job_rows("{").empty() && pipeline_job_rows(R"({"jobs":3})").empty() && pipeline_job_rows("").empty(),
        "a reply that is not a list of jobs gives no rows");
  const auto odd = pipeline_job_rows(R"({"jobs":[{"id":"a b/c?d","kind":"crawl","state":"running"}]})");
  check(odd.size() == 1 && odd[0].stop_path == "/jobs/pipeline/a%20b%2Fc%3Fd/cancel",
        "an id is escaped in the path (" + (odd.empty() ? std::string() : odd[0].stop_path) + ")");
}

void test_workbench_rows() {
  const auto rows = workbench_run_rows(R"({"runs":[
      {"id":"wb-1","name":"Night sweep","status":"running","progress":0.5},
      {"id":"wb-2","status":"waiting_gpu"},
      {"id":"wb-3","name":"","status":"Stopping"},
      {"id":"wb-4","name":"Scored","status":"scoring"},
      {"id":"wb-5","name":"Later","status":"queued"}, {"id":"wb-6","name":"Soon","status":"pending"},
      {"id":"y1","status":"done"}, {"id":"y2","status":"failed"}, {"id":"y3","status":"cancelled"},
      {"id":"y4","status":"completed"}, {"id":"y5"}, {"name":"no id","status":"running"}, null
  ]})");
  check(ids(rows) == "wb-1 wb-2 wb-3 wb-4 wb-5 wb-6", "runs that run or wait get a row (" + ids(rows) + ")");
  if (rows.size() != 6) return;
  check(rows[0].source == JobSource::kWorkbench, "a workbench run says it is one");
  check(rows[0].title == "Night sweep" && rows[0].state == "running", "the title is the run's name");
  check(rows[0].progress == 0.5, "a run's progress is kept when the server gives one");
  check(rows[0].screen == "jobs", "a run opens Job Queue, which lists runs");
  check(rows[0].stop_path == "/workbench/runs/wb-1/stop" && rows[0].stop_label == "Stop",
        "a run is stopped (" + rows[0].stop_path + ", " + rows[0].stop_label + ")");
  check(!rows[0].stopping, "a running run is not being stopped");
  check(rows[1].title == "wb-2" && rows[1].progress < 0.0,
        "a run with no name shows its id, and no progress");
  check(rows[2].title == "wb-3" && rows[2].stopping && rows[2].state == "stopping",
        "a run being stopped says so");
  check(ids(workbench_run_rows(R"({"jobs":[{"id":"wb-9","status":"running"}]})")) == "wb-9",
        "the older reply with jobs is read too");
  check(workbench_run_rows("[]").empty() && workbench_run_rows("nope").empty(), "a reply with no runs gives no rows");
}

void test_generation_row() {
  const auto rows = generation_queue_rows(R"({"jobs":[
      {"id":"g1","status":"pending"}, {"id":"g2","status":"kept"}, {"id":"g3","status":"Pending"},
      {"id":"g4","status":"rejected"}, {"id":"g5","status":"pending"}, {"id":"g6"}, 4
  ]})");
  check(rows.size() == 1, "waiting generation jobs share one row");
  if (rows.size() != 1) return;
  check(rows[0].source == JobSource::kGeneration && rows[0].id.empty(), "the row is the queue's, not one job's");
  check(rows[0].title == "Job Queue" && rows[0].detail == "3 waiting for review",
        "it counts the jobs that wait (" + rows[0].detail + ")");
  check(rows[0].screen == "jobs", "it opens Job Queue");
  check(rows[0].stop_path.empty() && rows[0].stop_label.empty() && !rows[0].stopping,
        "nothing stops a review queue");
  check(rows[0].progress < 0.0 && rows[0].state.empty(), "a review queue has no progress and no state");

  const auto one = generation_queue_rows(R"({"jobs":[{"id":"g1","status":"pending"}]})");
  check(one.size() == 1 && one[0].detail == "1 waiting for review", "one job waits");
  check(generation_queue_rows(R"({"jobs":[{"id":"g2","status":"kept"}]})").empty(), "no row when none waits");
  check(generation_queue_rows("{}").empty() && generation_queue_rows("x").empty(),
        "no row from a reply with no jobs");
}

JobListRow row(JobSource source, const std::string& id, const std::string& state) {
  JobListRow out;
  out.source = source;
  out.id = id;
  out.title = id;
  out.state = state;
  return out;
}

void test_order_and_count() {
  const std::vector<JobListRow> pipeline = {row(JobSource::kPipeline, "p-wait", "queued"),
                                            row(JobSource::kPipeline, "p-run", "running"),
                                            row(JobSource::kPipeline, "p-cancel", "cancelling")};
  const std::vector<JobListRow> workbench = {row(JobSource::kWorkbench, "w-gpu", "waiting_gpu"),
                                             row(JobSource::kWorkbench, "w-run", "scoring"),
                                             row(JobSource::kWorkbench, "w-pend", "pending"),
                                             row(JobSource::kWorkbench, "w-stop", "stopping")};
  const std::vector<JobListRow> generation = {row(JobSource::kGeneration, "", "")};
  const auto all = job_list_rows(pipeline, workbench, generation);
  check(ids(all) == "p-run p-cancel w-run w-stop p-wait w-gpu w-pend -",
        "what runs, then what waits, then the review queue (" + ids(all) + ")");
  check(active_job_count(all) == 7, "work in progress leaves the review queue out");
  check(active_job_count(generation) == 0 && active_job_count({}) == 0,
        "a review queue alone is no work in progress");
  check(waits_to_run(pipeline[0]) && waits_to_run(workbench[0]) && waits_to_run(workbench[2]), "queued rows wait");
  check(!waits_to_run(pipeline[1]) && !waits_to_run(pipeline[2]) && !waits_to_run(workbench[3]), "the others run");
  check(job_list_rows({}, {}, {}).empty(), "nothing gives an empty list");
}

void test_summary() {
  check(job_strip_summary({}).empty(), "nothing in the list, nothing to say");
  const auto queue_only = generation_queue_rows(R"({"jobs":[{"id":"g1","status":"pending"}]})");
  check(queue_only.size() == 1 && job_strip_summary(queue_only) == "Job Queue: 1 waiting for review",
        "with nothing in progress the line is what waits for review (" + job_strip_summary(queue_only) + ")");

  JobListRow extract = row(JobSource::kPipeline, "aa11", "running");
  extract.title = "Extract";
  extract.progress = 0.424;
  extract.detail = "frame 42/100";
  check(job_strip_summary({extract}) == "Extract: running 42% · frame 42/100",
        "one job: title, state, percent, detail (" + job_strip_summary({extract}) + ")");

  JobListRow sweep = row(JobSource::kWorkbench, "wb-1", "waiting_gpu");
  sweep.title = "Night sweep";
  check(job_strip_summary({sweep}) == "Night sweep: waiting for a GPU",
        "no percent and no detail when there is none (" + job_strip_summary({sweep}) + ")");

  JobListRow queue = row(JobSource::kGeneration, "", "");
  check(job_strip_summary({extract, sweep, queue}) == "Extract: running 42% · frame 42/100 (+1 more)",
        "more counts work in progress only (" + job_strip_summary({extract, sweep, queue}) + ")");
  extract.progress = 0.996;
  check(job_strip_summary({extract}).find("running 100%") != std::string::npos, "the percent is rounded");
  extract.progress = 0.0;
  check(job_strip_summary({extract}).find("running 0%") != std::string::npos, "zero is a percent, not unknown");
}

void test_row_words() {
  JobListRow extract = row(JobSource::kPipeline, "aa11", "running");
  extract.progress = 0.42;
  extract.detail = "frame 42/100";
  extract.stop_label = "Cancel";
  check(job_row_status(extract) == "running 42% · frame 42/100", "a row says its state, percent and detail");
  check(stop_button_text(extract) == "Cancel", "the stop button reads its label");
  extract.stopping = true;
  check(stop_button_text(extract) == "Cancelling…",
        "and what is under way once asked (" + stop_button_text(extract) + ")");

  JobListRow run = row(JobSource::kWorkbench, "wb-1", "queued");
  run.stop_label = "Stop";
  check(job_row_status(run) == "queued", "a row with no percent and no detail says its state alone");
  run.stopping = true;
  check(stop_button_text(run) == "Stopping…", "a run is stopping (" + stop_button_text(run) + ")");

  const auto queue =
      generation_queue_rows(R"({"jobs":[{"id":"g1","status":"pending"},{"id":"g2","status":"pending"}]})");
  check(queue.size() == 1 && job_row_status(queue[0]) == "2 waiting for review",
        "the review queue says how many wait, with no dot before it");
  check(queue.size() == 1 && stop_button_text(queue[0]).empty(), "and has no stop button text");
}

void test_screens() {
  check(screen_for_pipeline_kind("crawl") == "crawl" && screen_for_pipeline_kind("extract") == "extract" &&
            screen_for_pipeline_kind("frames") == "extract" && screen_for_pipeline_kind("stitch") == "stitch",
        "the kinds that have a screen");
  check(screen_for_pipeline_kind("Stitch") == "stitch", "whatever the case");
  for (const char* kind : {"enrich", "embed", "train", "eval", "sweep", "asset", "retain", "", "other"}) {
    check(screen_for_pipeline_kind(kind).empty(), std::string("no screen of its own for ") + kind);
  }
}

}  // namespace

int main() {
  test_pipeline_rows();
  test_workbench_rows();
  test_generation_row();
  test_order_and_count();
  test_summary();
  test_row_words();
  test_screens();
  std::cout << "job_list_tests: " << (g_checks - g_failures) << "/" << g_checks << " passed\n";
  return g_failures == 0 ? 0 : 1;
}
