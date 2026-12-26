// BackgroundJob: results arrive on the GUI thread, in order, and never after the job was
// replaced, cancelled or destroyed.

#include "support/stall_meter.hpp"
#include "ui/frame/background_job.hpp"

#include <QCoreApplication>
#include <QSemaphore>
#include <QThread>

#include <cstdio>
#include <memory>
#include <string>
#include <vector>

using rp::dashboard::common::BackgroundJob;
using rp::dashboard::test::StallMeter;

namespace {

int failures = 0;

void check(bool ok, const char* what) {
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
  if (!ok) ++failures;
}

// Work that waits for the test's permission, so "still running" is certain, not a matter of time.
struct Gate {
  QSemaphore entered, open;
  void pass() {
    entered.release();
    open.acquire();
  }
};

void results_arrive_on_the_gui_thread_in_order() {
  auto* gui = QThread::currentThread();
  std::vector<std::string> seen;
  bool worker_was_other = false, all_on_gui = true;
  BackgroundJob job;
  job.start(
      [&](const BackgroundJob::Handle& handle) {
        worker_was_other = QThread::currentThread() != gui;
        for (const char* step : {"one", "two"})
          handle.post([&, step] {
            all_on_gui = all_on_gui && QThread::currentThread() == gui;
            seen.push_back(step);
          });
        return std::string("done");
      },
      [&](std::string result) { seen.push_back(std::move(result)); });
  check(seen.empty(), "start() returns before the result");
  StallMeter meter;
  check(meter.pump_until([&] { return seen.size() == 3; }), "the result arrives");
  check(seen == std::vector<std::string>{"one", "two", "done"}, "posts keep their order");
  check(worker_was_other && all_on_gui, "work runs elsewhere, results on the GUI thread");
}

enum class End { Replace, Cancel, Destroy };

// The old work is still running when it is dropped, then finishes and tries to report.
void dropped_work_never_reports(End end, const char* what) {
  auto gate = std::make_shared<Gate>();
  auto finished = std::make_shared<QSemaphore>();
  bool old_reported = false, new_reported = false;
  auto job = std::make_unique<BackgroundJob>();
  job->start([gate, finished, &old_reported](const BackgroundJob::Handle& handle) {
    gate->pass();
    handle.post([&old_reported] { old_reported = true; });
    finished->release();
  });
  gate->entered.acquire();
  if (end == End::Replace)
    job->start([](const BackgroundJob::Handle&) { return 1; }, [&](int) { new_reported = true; });
  if (end == End::Cancel) job->cancel();
  if (end == End::Destroy) job.reset();
  gate->open.release();
  finished->acquire();
  StallMeter meter;
  if (end == End::Replace)
    check(meter.pump_until([&] { return new_reported; }), "the replacement reports");
  meter.pump_for(20);
  check(!old_reported, what);
}

// The harder case: the result is already waiting in the GUI thread's queue.
void a_queued_result_is_dropped_too() {
  auto finished = std::make_shared<QSemaphore>();
  bool reported = false;
  auto job = std::make_unique<BackgroundJob>();
  job->start([finished, &reported](const BackgroundJob::Handle& handle) {
    handle.post([&reported] { reported = true; });
    finished->release();
  });
  finished->acquire();
  job.reset();
  StallMeter meter;
  meter.pump_for(20);
  check(!reported, "a result queued before the widget went away is dropped");
}

void slow_processes_do_not_hold_up_images() {
  auto gate = std::make_shared<Gate>();
  std::vector<std::unique_ptr<BackgroundJob>> slow;
  for (int i = 0; i < 20; ++i) {
    slow.push_back(std::make_unique<BackgroundJob>(BackgroundJob::Kind::Process));
    slow.back()->start([gate](const BackgroundJob::Handle&) { gate->pass(); });
  }
  gate->entered.acquire();
  bool decoded = false;
  BackgroundJob image;
  image.start([](const BackgroundJob::Handle&) { return 1; }, [&](int) { decoded = true; });
  StallMeter meter;
  check(meter.pump_until([&] { return decoded; }), "an image decodes while every process is stuck");
  gate->open.release(20);
}

// Returns true when the work noticed. The job outlives the application, as a leaked widget's would.
bool closing_the_application_stops_the_work() {
  BackgroundJob job;
  auto noticed = std::make_shared<std::atomic<bool>>(false);
  auto entered = std::make_shared<QSemaphore>();
  int argc = 1;
  char name[] = "test";
  char* argv[] = {name, nullptr};
  {
    QCoreApplication app(argc, argv);
    job.start([noticed, entered](const BackgroundJob::Handle& handle) {
      entered->release();
      while (!handle.cancelled()) QThread::msleep(1);
      *noticed = true;
    });
    entered->acquire();
  }
  return *noticed;
}

}  // namespace

int main(int argc, char** argv) {
  {
    QCoreApplication app(argc, argv);
    results_arrive_on_the_gui_thread_in_order();
    dropped_work_never_reports(End::Replace, "replaced work never reports");
    dropped_work_never_reports(End::Cancel, "cancelled work never reports");
    dropped_work_never_reports(End::Destroy, "work of a destroyed job never reports");
    a_queued_result_is_dropped_too();
    slow_processes_do_not_hold_up_images();
  }
  check(closing_the_application_stops_the_work(), "closing the application stops running work");
  return failures ? 1 : 0;
}
