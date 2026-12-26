#pragma once

// Occupies every decode thread until released, so a test can look at a screen while its image
// is certain to be still decoding.

#include "ui/frame/background_job.hpp"

#include <QSemaphore>

#include <memory>
#include <vector>

namespace rp::dashboard::test {

class HoldDecodes {
 public:
  HoldDecodes() {
    for (int i = 0; i < kThreads; ++i) {
      jobs_.push_back(std::make_unique<common::BackgroundJob>());
      jobs_.back()->start([gate = gate_](const common::BackgroundJob::Handle&) {
        gate->entered.release();
        gate->open.acquire();
      });
    }
    gate_->entered.acquire(kThreads);
  }
  ~HoldDecodes() { release(); }

  void release() {
    if (!released_) gate_->open.release(kThreads);
    released_ = true;
  }

 private:
  static constexpr int kThreads = 4;
  struct Gate {
    QSemaphore entered, open;
  };
  std::shared_ptr<Gate> gate_ = std::make_shared<Gate>();
  std::vector<std::unique_ptr<common::BackgroundJob>> jobs_;
  bool released_ = false;
};

}  // namespace rp::dashboard::test
