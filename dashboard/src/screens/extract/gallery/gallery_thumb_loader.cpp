#include "gallery_thumb_loader.hpp"

#include <QImageReader>
#include <QMetaObject>
#include <QMutexLocker>
#include <QRunnable>

#include <algorithm>

namespace rp::dashboard::extract {
namespace {

QString cache_key(const QString& path, int size_px) {
    return path + QLatin1Char('@') + QString::number(size_px);
}

class ThumbDecodeTask : public QRunnable {
  public:
    ThumbDecodeTask(GalleryThumbLoader* loader, QString path, int size_px, quint64 generation)
        : loader_(loader), path_(std::move(path)), size_px_(size_px), generation_(generation) {
        setAutoDelete(true);
    }

    void run() override {
        const QImage image = decode_extract_image(path_, QSize(size_px_, size_px_));
        QMetaObject::invokeMethod(
            loader_,
            [loader = loader_, path = path_, image, generation = generation_, size_px = size_px_] {
                loader->deliver(path, image, generation, size_px);
            },
            Qt::QueuedConnection);
    }

  private:
    GalleryThumbLoader* loader_;
    QString path_;
    int size_px_;
    quint64 generation_;
};

}  // namespace

QImage decode_extract_image(const QString& path, const QSize& bound) {
    if (path.isEmpty()) return {};
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QSize stored = reader.size();
    if (stored.isValid() && bound.isValid() && bound.width() > 0 && bound.height() > 0 &&
        (stored.width() > bound.width() || stored.height() > bound.height())) {
        reader.setScaledSize(stored.scaled(bound, Qt::KeepAspectRatio).expandedTo(QSize(1, 1)));
    }
    return reader.read();
}

GalleryThumbLoader::GalleryThumbLoader(QObject* parent) : QObject(parent) {
    pool_.setMaxThreadCount(2);
}

GalleryThumbLoader::~GalleryThumbLoader() {
    pool_.clear();
    pool_.waitForDone();
}

void GalleryThumbLoader::set_size(int px) {
    const int next = px < 64 ? 64 : (px > 512 ? 512 : px);
    if (next == size_px_) return;
    size_px_ = next;
    bump_generation();
}

QImage GalleryThumbLoader::placeholder() const {
    QImage image(size_px_, size_px_, QImage::Format_RGB32);
    image.fill(0xFF18161A);
    return image;
}

QImage GalleryThumbLoader::cached(const QString& path) const {
    QMutexLocker lock(&mutex_);
    if (const auto* hit = cache_.object(cache_key(path, size_px_))) return *hit;
    return {};
}

void GalleryThumbLoader::bump_generation() {
    QMutexLocker lock(&mutex_);
    ++generation_;
    pending_.clear();
}

void GalleryThumbLoader::request(const QString& path) {
    if (path.isEmpty()) return;
    const int size_px = size_px_;
    const quint64 generation = generation_;
    const QString key = cache_key(path, size_px);
    {
        QMutexLocker lock(&mutex_);
        if (const auto* hit = cache_.object(key)) {
            const QImage image = *hit;
            lock.unlock();
            QMetaObject::invokeMethod(
                this,
                [this, path, image, generation, size_px] { deliver(path, image, generation, size_px); },
                Qt::QueuedConnection);
            return;
        }
        if (pending_.contains(key)) return;
        pending_.insert(key);
    }
    pool_.start(new ThumbDecodeTask(this, path, size_px, generation));
}

void GalleryThumbLoader::deliver(const QString& path, const QImage& image, quint64 generation,
                                 int size_px) {
    const QString key = cache_key(path, size_px);
    {
        QMutexLocker lock(&mutex_);
        pending_.remove(key);
        if (!image.isNull() && !cache_.contains(key)) {
            cache_.insert(key, new QImage(image), std::max(1, static_cast<int>(image.sizeInBytes() / 1024)));
        }
    }
    if (generation != generation_ || size_px != size_px_) return;
    emit thumb_ready(path, image, generation);
}

}  // namespace rp::dashboard::extract
