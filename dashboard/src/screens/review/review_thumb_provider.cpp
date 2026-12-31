// Off-UI-thread thumbnail generation with memory + disk caching (#240).
#include "model_preview.hpp"
#include "review_thumb_provider.hpp"

#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QSize>
#include <QThreadPool>

#include <utility>

#include "review_model.hpp"

namespace rp::dashboard::review {

namespace {

// Runs on a pool thread: disk cache -> local scaled decode -> HTTP fallback.
class ThumbTask : public QRunnable {
 public:
  ThumbTask(ThumbnailProvider* provider, QString key, QString root, QString rel, long long mtime,
            int px, QString worktree, std::optional<rp::dashboard::ApiTarget> target,
            QMap<QString, QString> roots, QString cache_file)
      : provider_(provider),
        key_(std::move(key)),
        root_(std::move(root)),
        rel_(std::move(rel)),
        mtime_(mtime),
        px_(px),
        worktree_(std::move(worktree)),
        target_(std::move(target)),
        roots_(std::move(roots)),
        cache_file_(std::move(cache_file)) {}

  void run() override {
    QImage image;
    const bool model = is_supported_model_extension(rel_);
    if (!model && is_known_model_extension(rel_)) {
      image = model_state_thumbnail(QStringLiteral("Unsupported model extension"), px_);
      QMetaObject::invokeMethod(provider_, "deliver", Qt::QueuedConnection,
                                Q_ARG(QString, key_), Q_ARG(QImage, image));
      return;
    }
    // 1. Disk cache (skipped for unknown-version requests).
    if (!cache_file_.isEmpty()) {
      QFileInfo info(cache_file_);
      if (info.isFile() && info.size() > 0) {
        QImageReader reader(cache_file_);
        image = reader.read();
      }
    }
    // 2. Local scaled decode. A named worktree is fetched over HTTP so another
    // checkout's file is not taken from this repo root.
    if (image.isNull() && worktree_.isEmpty()) {
      const QString dir = roots_.value(root_);
      if (!dir.isEmpty()) {
        const QString path = dir + QLatin1Char('/') + rel_;
        QFileInfo info(path);
        if (info.isFile() && model) {
          QFile file(path);
          if (info.size() <= 128 * 1024 * 1024 && file.open(QIODevice::ReadOnly))
            image = model_thumbnail(file.readAll(), px_);
        } else if (info.isFile()) {
          QImageReader reader(path);
          reader.setAutoTransform(true);
          const QSize full = reader.size();
          if (full.isValid()) {
            // Cap the largest side at px; decode-time scaling keeps big
            // concept PNGs cheap.
            const int w = full.width();
            const int h = full.height();
            const int longest = w > h ? w : h;
            if (longest > px_) {
              const qreal factor = static_cast<qreal>(px_) / static_cast<qreal>(longest);
              reader.setScaledSize(
                  QSize(qMax(1, static_cast<int>(w * factor)),
                        qMax(1, static_cast<int>(h * factor))));
            }
          }
          image = reader.read();
        }
      }
    }
    // 3. HTTP fallback (packs without local roots, foreign servers).
    if (image.isNull() && target_) {
      // This is a pool thread, so it gets a client of its own.
      rp::dashboard::ApiClient client(*target_);
      rp::dashboard::ApiRequest request;
      request.path = QStringLiteral("/media/file?root=") + root_ + QStringLiteral("&path=") +
                     QString::fromStdString(url_encode(stdstr(rel_)));
      if (!worktree_.isEmpty()) {
        request.path += QStringLiteral("&worktree=") +
                        QString::fromStdString(url_encode(stdstr(worktree_)));
      }
      request.timeout_ms = 8000;
      request.parse_json = false;
      QByteArray bytes;
      QEventLoop loop;
      client.send(request, &loop, [&bytes, &loop](const rp::dashboard::ApiResponse& reply) {
        if (reply.ok) bytes = reply.raw_body;
        loop.quit();
      });
      loop.exec();
      QImage decoded;
      if (model && !bytes.isEmpty()) image = model_thumbnail(bytes, px_);
      else if (decoded.loadFromData(bytes)) {
        const int w = decoded.width();
        const int h = decoded.height();
        const int longest = w > h ? w : h;
        if (longest > px_) {
          const qreal factor = static_cast<qreal>(px_) / static_cast<qreal>(longest);
          decoded = decoded.scaled(
              qMax(1, static_cast<int>(w * factor)), qMax(1, static_cast<int>(h * factor)),
              Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
        image = decoded;
      }
    }
    // Persist to the disk cache (best effort; unknown-version entries skip).
    if (!image.isNull() && !cache_file_.isEmpty()) {
      QImageWriter writer(cache_file_);
      writer.write(image);
    }
    if (model && image.isNull()) image = model_thumbnail({}, px_);
    QMetaObject::invokeMethod(provider_, "deliver", Qt::QueuedConnection,
                              Q_ARG(QString, key_), Q_ARG(QImage, image));
  }

 private:
  static std::string stdstr(const QString& s) { return s.toStdString(); }

  ThumbnailProvider* provider_;
  QString key_;
  QString root_;
  QString rel_;
  long long mtime_;
  int px_;
  QString worktree_;
  std::optional<rp::dashboard::ApiTarget> target_;
  QMap<QString, QString> roots_;
  QString cache_file_;
};

constexpr int kDiskCacheMaxFiles = 4000;

}  // namespace

ThumbnailProvider::ThumbnailProvider(QObject* parent) : QObject(parent) {}

ThumbnailProvider::~ThumbnailProvider() {
  // Pending tasks hold `this`; let the pool drain before members die.
  QThreadPool::globalInstance()->waitForDone(10000);
}

void ThumbnailProvider::set_disk_cache_dir(const QString& dir) {
  cache_dir_ = dir;
  if (!cache_dir_.isEmpty()) {
    QDir().mkpath(cache_dir_);
    prune_disk_cache();
  }
}

void ThumbnailProvider::set_local_roots(const QMap<QString, QString>& roots) { roots_ = roots; }

QString ThumbnailProvider::cache_file_for(const QString& key) const {
  if (cache_dir_.isEmpty()) return QString();
  return cache_dir_ + QLatin1Char('/') +
         QString::fromStdString(thumb_cache_filename(key.toStdString()));
}

QString ThumbnailProvider::request(const QString& root, const QString& rel, long long mtime,
                                   int px, const QString& worktree) {
  std::string key_src = thumb_cache_key(root.toStdString(), rel.toStdString(), mtime, px);
  if (!worktree.isEmpty()) key_src += "|" + worktree.toStdString();
  const QString key = QString::fromStdString(key_src);
  {
    QMutexLocker lock(&mutex_);
    if (const auto* hit = memory_.object(key)) {
      const QImage image = *hit;
      QMetaObject::invokeMethod(this, "deliver", Qt::QueuedConnection, Q_ARG(QString, key),
                                Q_ARG(QImage, image));
      return key;
    }
    if (pending_.contains(key)) return key;  // one in-flight task per key
    pending_.insert(key);
  }
  const QString cache_file = mtime > 0 ? cache_file_for(key) : QString();
  auto* task =
      new ThumbTask(this, key, root, rel, mtime, px, worktree, target_, roots_, cache_file);
  QThreadPool::globalInstance()->start(task);
  return key;
}

void ThumbnailProvider::deliver(const QString& key, const QImage& image) {
  if (!image.isNull()) {
    QMutexLocker lock(&mutex_);
    if (!memory_.contains(key)) memory_.insert(key, new QImage(image), image.sizeInBytes());
    pending_.remove(key);
  } else {
    QMutexLocker lock(&mutex_);
    pending_.remove(key);
  }
  emit thumbReady(key, image);
}

void ThumbnailProvider::clear_memory_cache() {
  QMutexLocker lock(&mutex_);
  memory_.clear();
}

void ThumbnailProvider::prune_disk_cache() {
  QDir dir(cache_dir_);
  const QFileInfoList entries =
      dir.entryInfoList({QStringLiteral("*.png")}, QDir::Files, QDir::Time);
  if (entries.size() <= kDiskCacheMaxFiles) return;
  for (int i = 0; i < entries.size() - kDiskCacheMaxFiles; ++i) {
    QFile::remove(entries.at(i).absoluteFilePath());
  }
}

}  // namespace rp::dashboard::review
