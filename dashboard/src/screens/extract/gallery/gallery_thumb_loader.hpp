#pragma once

// Off-GUI-thread decode for Extract gallery thumbnails and the frame lightbox.
// Workers return QImage; QPixmap conversion stays on the GUI thread.

#include <QCache>
#include <QImage>
#include <QMutex>
#include <QObject>
#include <QSet>
#include <QSize>
#include <QString>
#include <QThreadPool>

#include <atomic>
#include <memory>

namespace rp::dashboard::extract {

// Decode `path` with QImageReader. An empty `bound` keeps native pixels.
// A valid bound uses decode-time scaling so the worker never materializes a
// full-resolution frame just to paint a thumbnail.
QImage decode_extract_image(const QString& path, const QSize& bound = {});

class GalleryThumbLoader : public QObject {
    Q_OBJECT

  public:
    explicit GalleryThumbLoader(QObject* parent = nullptr);
    ~GalleryThumbLoader() override;

    void set_size(int px);
    int size() const { return size_px_; }

    QImage placeholder() const;
    QImage cached(const QString& path) const;

    // Queue a scaled decode. Cache hits emit thumb_ready on the next event-loop
    // turn. A superseded generation drops the result.
    void request(const QString& path);
    void bump_generation();
    quint64 generation() const { return generation_; }
    void deliver(const QString& path, const QImage& image, quint64 generation, int size_px);

  signals:
    void thumb_ready(const QString& path, const QImage& image, quint64 generation);

  private:
    void post_deliver(const QString& path, const QImage& image, quint64 generation, int size_px);

    int size_px_{160};
    quint64 generation_{1};
    QThreadPool pool_;
    QCache<QString, QImage> cache_{32 * 1024 * 1024};
    QSet<QString> pending_;
    mutable QMutex mutex_;
    std::shared_ptr<std::atomic<bool>> alive_{std::make_shared<std::atomic<bool>>(true)};
};

}  // namespace rp::dashboard::extract
