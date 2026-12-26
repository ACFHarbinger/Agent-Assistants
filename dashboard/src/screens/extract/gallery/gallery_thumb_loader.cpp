#include "gallery_thumb_loader.hpp"

#include <QCoreApplication>
#include <QImageReader>
#include <QMetaObject>
#include <QMutexLocker>
#include <QPointer>
#include <QRunnable>

#include <algorithm>
#include <limits>

namespace rp::dashboard::extract {
namespace {

QString cache_key(const QString& path, int size_px) {
    return path + QLatin1Char('@') + QString::number(size_px);
}

int cache_cost(const QImage& image) {
    const qsizetype bytes = image.sizeInBytes();
    if (bytes <= 1) return 1;
    if (bytes > std::numeric_limits<int>::max()) return std::numeric_limits<int>::max();
    return static_cast<int>(bytes);
}

class ThumbDecodeTask : public QRunnable {
  public:
    ThumbDecodeTask(GalleryThumbLoader* loader, std::shared_ptr<std::atomic<bool>> alive, QString path,
                    int size_px, quint64 generation)
        : loader_(loader),
          alive_(std::move(alive)),
          path_(std::move(path)),
          size_px_(size_px),
          generation_(generation) {
        setAutoDelete(true);
    }

    void run() override {
        const QImage image = decode_extract_image(path_, QSize(size_px_, size_px_));
        QObject* app = QCoreApplication::instance();
        if (!app) return;
        QMetaObject::invokeMethod(
            app,
            [loader = loader_, alive = alive_, path = path_, image, generation = generation_,
             size_px = size_px_] {
                // Check on the GUI thread: the loader may already be gone.
                if (!alive || !alive->load(std::memory_order_acquire)) return;
                QPointer<GalleryThumbLoader> self(loader);
                if (!self) return;
                self->deliver(path, image, generation, size_px);
            },
            Qt::QueuedConnection);
    }

  private:
    GalleryThumbLoader* loader_;
    std::shared_ptr<std::atomic<bool>> alive_;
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
    alive_->store(false, std::memory_order_release);
    bump_generation();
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

void GalleryThumbLoader::post_deliver(const QString& path, const QImage& image, quint64 generation,
                                      int size_px) {
    QPointer<GalleryThumbLoader> self(this);
    const auto alive = alive_;
    QObject* app = QCoreApplication::instance();
    if (!app) return;
    QMetaObject::invokeMethod(
        app,
        [self, alive, path, image, generation, size_px] {
            if (!self || !alive || !alive->load(std::memory_order_acquire)) return;
            self->deliver(path, image, generation, size_px);
        },
        Qt::QueuedConnection);
}

void GalleryThumbLoader::request(const QString& path) {
    if (path.isEmpty() || !alive_->load(std::memory_order_acquire)) return;
    const int size_px = size_px_;
    const quint64 generation = generation_;
    const QString key = cache_key(path, size_px);
    {
        QMutexLocker lock(&mutex_);
        if (const auto* hit = cache_.object(key)) {
            const QImage image = *hit;
            lock.unlock();
            post_deliver(path, image, generation, size_px);
            return;
        }
        if (pending_.contains(key)) return;
        pending_.insert(key);
    }
    pool_.start(new ThumbDecodeTask(this, alive_, path, size_px, generation));
}

void GalleryThumbLoader::deliver(const QString& path, const QImage& image, quint64 generation,
                                 int size_px) {
    if (!alive_->load(std::memory_order_acquire)) return;
    const QString key = cache_key(path, size_px);
    {
        QMutexLocker lock(&mutex_);
        pending_.remove(key);
        if (!image.isNull() && !cache_.contains(key)) {
            cache_.insert(key, new QImage(image), cache_cost(image));
        }
    }
    if (generation != generation_ || size_px != size_px_) return;
    emit thumb_ready(path, image, generation);
}

}  // namespace rp::dashboard::extract
