#pragma once

// Decodes task images on worker threads and hands back scaled copies on the GUI thread.
//
// A request belongs to the widget that asked for it. It is dropped, not delivered, when that
// widget is gone or drop_waiting() ran first, so a decode that finishes late cannot put an image
// on a task that is no longer shown. All members are called from the GUI thread.

#include <QCache>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QPointer>
#include <QSize>
#include <QString>
#include <QThreadPool>

#include <atomic>
#include <functional>
#include <memory>
#include <vector>

namespace rp::dashboard::tasks {

class TaskImageLoader : public QObject {
  Q_OBJECT

 public:
  // Runs on a worker thread. Returns a null image when the file cannot be read.
  using Decoder = std::function<QImage(const QString& path, const QSize& bound)>;
  // Runs on the GUI thread. The image is null when the file cannot be read.
  using Done = std::function<void(const QImage&)>;

  explicit TaskImageLoader(QObject* parent = nullptr);
  ~TaskImageLoader() override;

  // `path` decoded to fit inside `bound`, keeping its aspect ratio and never enlarged.
  // `done` runs at most once, and always from the event loop, also for a cached image.
  void request(const QString& path, const QSize& bound, QObject* receiver, Done done);
  // Forgets every request made so far. A decode that has not started is skipped; one that is
  // running is finished and not delivered.
  void drop_waiting();

  // The default decoder: QImageReader with the scaled size set before reading.
  static QImage decode_scaled(const QString& path, const QSize& bound);

  // For tests. Set the decoder before the first request.
  void set_decoder(Decoder decoder);
  int pending() const { return static_cast<int>(jobs_.size()); }
  int delivered() const { return delivered_; }
  int dropped() const { return dropped_; }

 private:
  struct Waiter {
    QPointer<QObject> receiver;
    Done done;
  };
  struct Job {
    QString path;
    QSize bound;
    std::vector<Waiter> waiters;
    // Read by the worker just before it decodes.
    std::shared_ptr<std::atomic<bool>> wanted;
  };

  void start(const QString& key);
  void finish(const QString& key, const QImage& image, bool skipped);

  Decoder decoder_;
  QThreadPool pool_;
  QHash<QString, Job> jobs_;
  QCache<QString, QImage> cache_;  // cost in KiB
  unsigned generation_ = 0;
  int delivered_ = 0;
  int dropped_ = 0;
};

}  // namespace rp::dashboard::tasks
