#pragma once

// Longest time the GUI thread went without returning to its event loop. Include the calls
// under test in the measured stretch: a blocking call counts as a gap.

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>

#include <algorithm>
#include <functional>

namespace rp::dashboard::test {

class StallMeter {
 public:
  StallMeter() { gap_.start(); }

  // Runs the event loop until `done`, or for `timeout_ms`. Returns whether it was done.
  bool pump_until(const std::function<bool()>& done, int timeout_ms = 10000) {
    QElapsedTimer total;
    total.start();
    while (true) {
      note();
      if (done()) return true;
      if (total.elapsed() > timeout_ms) return false;
      QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 10);
      QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }
  }
  void pump_for(int ms) {
    pump_until([] { return false; }, ms);
  }

  // Milliseconds, including the time since the last pump.
  qint64 longest_gap() {
    note();
    return longest_;
  }

 private:
  void note() { longest_ = std::max(longest_, gap_.restart()); }

  QElapsedTimer gap_;
  qint64 longest_ = 0;
};

}  // namespace rp::dashboard::test
