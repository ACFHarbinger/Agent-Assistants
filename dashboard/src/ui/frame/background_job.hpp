#pragma once

// Work a widget needs done off the GUI thread: decoding an image, running ffmpeg, writing files.
//
// A widget keeps one BackgroundJob per thing it shows. Starting it again replaces the running
// work, and destroying it cancels. Neither waits, so `work` must own what it uses: capture by
// value, never `this`. `done` and posted functions run on the GUI thread and only while the job
// is alive and not replaced, so those may use the widget.

#include <atomic>
#include <functional>
#include <memory>
#include <utility>

namespace rp::dashboard::common {

class BackgroundJob {
 public:
  // Separate threads, so a slow ffmpeg cannot hold up an image.
  enum class Kind { Decode, Process };

  // What the work sees of its job. Copyable; use it on the worker thread.
  class Handle {
   public:
    // True once nobody wants the result. Long work should look often.
    bool cancelled() const;
    // Runs `fn` on the GUI thread, in the order posted, unless the job was cancelled by then.
    void post(std::function<void()> fn) const;

   private:
    friend class BackgroundJob;
    explicit Handle(std::shared_ptr<std::atomic<bool>> cancelled)
        : cancelled_(std::move(cancelled)) {}
    std::shared_ptr<std::atomic<bool>> cancelled_;
  };

  explicit BackgroundJob(Kind kind = Kind::Decode) : kind_(kind) {}
  ~BackgroundJob() { cancel(); }
  BackgroundJob(const BackgroundJob&) = delete;
  BackgroundJob& operator=(const BackgroundJob&) = delete;

  void start(std::function<void(const Handle&)> work);

  // Passes what `work` returns to `done`. Return QImage, not QPixmap: pixmaps are GUI-only.
  template <class Work, class Done>
  void start(Work work, Done done) {
    start([work = std::move(work), done = std::move(done)](const Handle& job) mutable {
      auto result = work(job);
      job.post([result = std::move(result), done = std::move(done)]() mutable {
        done(std::move(result));
      });
    });
  }

  void cancel();

 private:
  Kind kind_;
  std::shared_ptr<std::atomic<bool>> cancelled_;
};

}  // namespace rp::dashboard::common
