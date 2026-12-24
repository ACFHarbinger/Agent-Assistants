#include "task_image_loader.hpp"

#include <QDateTime>
#include <QFileInfo>
#include <QImageIOHandler>
#include <QImageReader>
#include <QMetaObject>

#include <algorithm>
#include <utility>

namespace rp::dashboard::tasks {

namespace {

// Two at a time: a 4K frame is about 33 MB while it is being decoded, and the GUI thread keeps a
// core to itself on a small machine.
constexpr int kWorkers = 2;
constexpr int kCacheKiB = 96 * 1024;

// A file replaced under the same path gets a new key.
QString cache_key(const QString& path, const QSize& bound) {
  const QFileInfo info(path);
  return QStringLiteral("%1x%2|%3|%4|%5")
      .arg(bound.width())
      .arg(bound.height())
      .arg(info.size())
      .arg(info.lastModified().toMSecsSinceEpoch())
      .arg(path);
}

}  // namespace

TaskImageLoader::TaskImageLoader(QObject* parent)
    : QObject(parent), decoder_(&TaskImageLoader::decode_scaled), cache_(kCacheKiB) {
  pool_.setMaxThreadCount(kWorkers);
}

TaskImageLoader::~TaskImageLoader() {
  // Workers post their result to `this`, so none may outlive it.
  for (Job& job : jobs_) job.wanted->store(false);
  pool_.clear();
  pool_.waitForDone();
}

void TaskImageLoader::set_decoder(Decoder decoder) { decoder_ = std::move(decoder); }

QImage TaskImageLoader::decode_scaled(const QString& path, const QSize& bound) {
  QImageReader reader(path);
  reader.setAutoTransform(true);
  const QSize stored = reader.size();
  if (stored.isValid() && bound.isValid()) {
    // The scaled size applies before a rotation from the file's metadata.
    QSize limit = bound;
    if (reader.transformation().testFlag(QImageIOHandler::TransformationRotate90)) limit.transpose();
    if (stored.width() > limit.width() || stored.height() > limit.height()) {
      reader.setScaledSize(stored.scaled(limit, Qt::KeepAspectRatio).expandedTo(QSize(1, 1)));
    }
  }
  return reader.read();
}

void TaskImageLoader::request(const QString& path, const QSize& bound, QObject* receiver, Done done) {
  const QString key = cache_key(path, bound);
  if (const QImage* hit = cache_.object(key)) {
    QMetaObject::invokeMethod(
        this,
        [this, image = *hit, generation = generation_,
         waiter = Waiter{receiver, std::move(done)}]() {
          if (generation != generation_ || !waiter.receiver) {
            ++dropped_;
            return;
          }
          ++delivered_;
          waiter.done(image);
        },
        Qt::QueuedConnection);
    return;
  }
  if (auto it = jobs_.find(key); it != jobs_.end()) {
    it->waiters.push_back({receiver, std::move(done)});
    it->wanted->store(true);
    return;
  }
  Job job;
  job.path = path;
  job.bound = bound;
  job.waiters.push_back({receiver, std::move(done)});
  job.wanted = std::make_shared<std::atomic<bool>>(true);
  jobs_.insert(key, std::move(job));
  start(key);
}

void TaskImageLoader::start(const QString& key) {
  const Job& job = jobs_[key];
  pool_.start([this, key, path = job.path, bound = job.bound, wanted = job.wanted]() {
    const bool skipped = !wanted->load();
    QImage image = skipped ? QImage() : decoder_(path, bound);
    QMetaObject::invokeMethod(
        this, [this, key, image = std::move(image), skipped]() { finish(key, image, skipped); },
        Qt::QueuedConnection);
  });
}

void TaskImageLoader::drop_waiting() {
  ++generation_;
  for (Job& job : jobs_) {
    job.waiters.clear();
    job.wanted->store(false);
  }
}

void TaskImageLoader::finish(const QString& key, const QImage& image, bool skipped) {
  auto it = jobs_.find(key);
  if (it == jobs_.end()) return;
  if (skipped && !it->waiters.empty()) {
    // Asked for again after the worker had already decided to skip it.
    start(key);
    return;
  }
  const Job job = std::move(*it);
  jobs_.erase(it);
  if (!image.isNull()) {
    cache_.insert(key, new QImage(image),
                  static_cast<qsizetype>(std::max<qsizetype>(1, image.sizeInBytes() / 1024)));
  }
  if (job.waiters.empty()) {
    if (!skipped) ++dropped_;
    return;
  }
  // A callback can synchronously close the view or rebuild its selection.
  // This batch has already left jobs_, so drop_waiting() cannot clear it.
  const QPointer<TaskImageLoader> alive(this);
  const auto generation = generation_;
  for (const Waiter& waiter : job.waiters) {
    if (!alive) return;
    if (generation != generation_ || !waiter.receiver) {
      ++dropped_;
      continue;
    }
    ++delivered_;
    waiter.done(image);
  }
}

}  // namespace rp::dashboard::tasks
