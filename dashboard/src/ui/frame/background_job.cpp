#include "background_job.hpp"

#include <QCoreApplication>
#include <QMetaObject>
#include <QThreadPool>

namespace rp::dashboard::common {
namespace {

// Set while the application closes, so running work stops early.
std::atomic<bool> closing{false};

struct Pools {
  QThreadPool decode, process;
  Pools() {
    decode.setMaxThreadCount(4);
    process.setMaxThreadCount(8);
  }
};
Pools* pools = nullptr;

// Runs as the QApplication is destroyed, while it can still be posted to.
void close_pools() {
  closing = true;
  delete pools;  // waits for the running work
  pools = nullptr;
  closing = false;
}

QThreadPool& pool_for(BackgroundJob::Kind kind) {
  if (!pools) {
    pools = new Pools;
    qAddPostRoutine(close_pools);
  }
  return kind == BackgroundJob::Kind::Decode ? pools->decode : pools->process;
}

}  // namespace

bool BackgroundJob::Handle::cancelled() const { return *cancelled_ || closing; }

void BackgroundJob::Handle::post(std::function<void()> fn) const {
  if (cancelled()) return;
  QMetaObject::invokeMethod(
      QCoreApplication::instance(),
      [cancelled = cancelled_, fn = std::move(fn)] {
        if (!*cancelled) fn();
      },
      Qt::QueuedConnection);
}

void BackgroundJob::start(std::function<void(const Handle&)> work) {
  cancel();
  if (!QCoreApplication::instance()) return;
  cancelled_ = std::make_shared<std::atomic<bool>>(false);
  pool_for(kind_).start([job = Handle(cancelled_), work = std::move(work)] {
    if (!job.cancelled()) work(job);
  });
}

void BackgroundJob::cancel() {
  if (cancelled_) *cancelled_ = true;
}

}  // namespace rp::dashboard::common
