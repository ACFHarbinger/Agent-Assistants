#pragma once

// Occupies every thread of one kind of BackgroundJob until released, so a test can look at a
// screen while its work is certain not to be done.

#include "ui/frame/background_job.hpp"

#include <QSemaphore>

#include <memory>
#include <vector>

namespace rp::dashboard::test {

class HoldJobs {
 public:
  using Kind = common::BackgroundJob::Kind;

  explicit HoldJobs(Kind kind = Kind::Decode) : threads_(kind == Kind::Decode ? 4 : 8) {
    for (int i = 0; i < threads_; ++i) {
      jobs_.push_back(std::make_unique<common::BackgroundJob>(kind));
      jobs_.back()->start([gate = gate_](const common::BackgroundJob::Handle&) {
        gate->entered.release();
        gate->open.acquire();
      });
    }
    gate_->entered.acquire(threads_);
  }
  ~HoldJobs() { release(); }

  void release() {
    if (!released_) gate_->open.release(threads_);
    released_ = true;
  }

 private:
  struct Gate {
    QSemaphore entered, open;
  };
  const int threads_;
  std::shared_ptr<Gate> gate_ = std::make_shared<Gate>();
  std::vector<std::unique_ptr<common::BackgroundJob>> jobs_;
  bool released_ = false;
};

}  // namespace rp::dashboard::test
