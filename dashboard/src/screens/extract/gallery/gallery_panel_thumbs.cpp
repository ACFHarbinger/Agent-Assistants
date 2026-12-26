#include "gallery_panel.hpp"

#include "gallery_thumb_loader.hpp"

#include <QIcon>
#include <QListWidget>
#include <QPixmap>
#include <QScrollBar>
#include <QTimer>

namespace rp::dashboard::extract {

ExtractGalleryPanel::~ExtractGalleryPanel() = default;

void ExtractGalleryPanel::request_visible_thumbs() {
    if (!grid_view_ || !thumbs_) return;
    const QRect viewport = grid_view_->viewport()->rect();
    const int margin = thumb_size_px_ * 2;
    const QRect window = viewport.adjusted(0, -margin, 0, margin);
    bool any_laid_out = false;
    int fallback = 0;
    for (int i = 0; i < grid_view_->count(); ++i) {
        auto* item = grid_view_->item(i);
        if (!item) continue;
        const QString path = item->data(Qt::UserRole + 1).toString();
        if (path.isEmpty()) continue;
        const QRect cell = grid_view_->visualItemRect(item);
        if (cell.isValid() && cell.width() > 0 && cell.height() > 0) any_laid_out = true;
        const bool visible = cell.isValid() && window.intersects(cell);
        if (any_laid_out && !visible) continue;
        if (!any_laid_out && fallback >= 64) break;
        ++fallback;
        if (const QImage hit = thumbs_->cached(path); !hit.isNull()) {
            item->setIcon(QIcon(QPixmap::fromImage(hit)));
            continue;
        }
        thumbs_->request(path);
    }
}

void ExtractGalleryPanel::on_thumb_ready(const QString& path, const QImage& image, quint64 generation) {
    if (!grid_view_ || !thumbs_ || generation != thumbs_->generation()) return;
    if (image.isNull()) return;
    const QIcon icon(QPixmap::fromImage(image));
    for (int i = 0; i < grid_view_->count(); ++i) {
        auto* item = grid_view_->item(i);
        if (item && item->data(Qt::UserRole + 1).toString() == path) item->setIcon(icon);
    }
}

void ExtractGalleryPanel::schedule_visible_thumbs() {
    QTimer::singleShot(0, this, [this] { request_visible_thumbs(); });
}

}  // namespace rp::dashboard::extract
