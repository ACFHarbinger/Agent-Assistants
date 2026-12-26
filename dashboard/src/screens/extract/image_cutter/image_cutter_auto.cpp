#include "image_cutter_panel.hpp"

#include <QMouseEvent>
#include <QPainter>
#include <QPen>

#include <algorithm>
#include <cmath>

namespace rp::dashboard::extract {

SheetOverlayCanvas::SheetOverlayCanvas(QWidget* parent) : QWidget(parent) {
    setMinimumSize(320, 240);
}

void SheetOverlayCanvas::set_image(const QImage& image) {
    image_ = image;
    update_canvas_size(last_viewport_);
    update();
}

void SheetOverlayCanvas::set_rects(const std::vector<SheetCutRect>& rects) { rects_ = rects; update(); }

void SheetOverlayCanvas::set_panels(const std::vector<DetectedPanel>& panels) {
    panels_ = panels;
    drag_panel_ = -1;
    drag_vertex_ = -1;
    update();
}

void SheetOverlayCanvas::set_fit_mode(bool fit, const QSize& viewport_size) {
    fit_mode_ = fit;
    if (viewport_size.isValid()) last_viewport_ = viewport_size;
    update_canvas_size(last_viewport_);
    update();
}

void SheetOverlayCanvas::set_zoom(double zoom) {
    fit_mode_ = false;
    zoom_ = std::clamp(zoom, 0.1, 8.0);
    update_canvas_size(last_viewport_);
    update();
}

void SheetOverlayCanvas::update_canvas_size(const QSize& viewport_size) {
    if (viewport_size.isValid()) last_viewport_ = viewport_size;
    if (image_.isNull()) {
        resize(std::max(320, last_viewport_.width()), std::max(240, last_viewport_.height()));
        return;
    }
    if (fit_mode_ && last_viewport_.width() > 24 && last_viewport_.height() > 24) {
        const double sx = static_cast<double>(last_viewport_.width() - 16) /
                          static_cast<double>(image_.width());
        const double sy = static_cast<double>(last_viewport_.height() - 16) /
                          static_cast<double>(image_.height());
        zoom_ = std::clamp(std::min(sx, sy), 0.05, 8.0);
    }
    const int cw = std::max(1, static_cast<int>(image_.width() * zoom_));
    const int ch = std::max(1, static_cast<int>(image_.height() * zoom_));
    resize(cw + 16, ch + 16);
}

void SheetOverlayCanvas::paintEvent(QPaintEvent* /*event*/) {
    QPainter p(this);
    p.fillRect(rect(), QColor(20, 18, 22));
    if (image_.isNull()) {
        p.setPen(QColor(154, 167, 189));
        p.drawText(rect(), Qt::AlignCenter,
                   "Load a strip, sprite-sheet, or comic page to preview cut overlay");
        return;
    }

    const QRectF dst(8.0, 8.0, image_.width() * zoom_, image_.height() * zoom_);
    p.setRenderHint(QPainter::SmoothPixmapTransform, zoom_ < 2.0);
    p.drawImage(dst, image_);

    QFont badge_font = p.font();
    badge_font.setPointSize(8);
    badge_font.setBold(true);
    p.setFont(badge_font);

    if (!panels_.empty()) {
        p.setRenderHint(QPainter::Antialiasing, true);
        for (const auto& panel : panels_) {
            QPolygonF screen_poly;
            for (const auto& pt : panel.polygon) {
                screen_poly.append(QPointF(8.0 + pt.x() * zoom_, 8.0 + pt.y() * zoom_));
            }
            QPen pen(QColor(99, 179, 237));
            pen.setWidth(2);
            p.setPen(pen);
            p.setBrush(QColor(99, 179, 237, 28));
            p.drawPolygon(screen_poly);

            // Draggable vertex handles
            p.setPen(QPen(Qt::white, 1));
            p.setBrush(QColor(245, 176, 65));
            for (const auto& pt : screen_poly) {
                p.drawRect(QRectF(pt.x() - 4.0, pt.y() - 4.0, 8.0, 8.0));
            }

            const QRectF bb = screen_poly.boundingRect();
            const QRectF tag(bb.left() + 4, bb.top() + 4, 30, 16);
            p.fillRect(tag, QColor(0, 0, 0, 180));
            p.setPen(Qt::white);
            p.drawText(tag, Qt::AlignCenter, QString("#%1").arg(panel.index));
        }
        return;
    }

    for (const auto& r : rects_) {
        const QRectF box(8.0 + r.x * zoom_, 8.0 + r.y * zoom_, r.w * zoom_, r.h * zoom_);
        QPen pen(r.partial ? QColor(245, 176, 65) : QColor(72, 209, 204));
        pen.setWidth(2);
        pen.setStyle(r.partial ? Qt::DashLine : Qt::SolidLine);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        p.drawRect(box);

        if (box.width() >= 28 && box.height() >= 18) {
            const QRectF tag(box.left() + 2, box.top() + 2, 30, 15);
            p.fillRect(tag, QColor(0, 0, 0, 170));
            p.setPen(Qt::white);
            p.drawText(tag, Qt::AlignCenter, QString("#%1").arg(r.index));
        }
    }
}

void SheetOverlayCanvas::move_panel_vertex(int panel_index, int vertex_index, const QPoint& img_pos) {
    if (panel_index < 0 || static_cast<size_t>(panel_index) >= panels_.size()) return;
    auto& poly = panels_[static_cast<size_t>(panel_index)].polygon;
    if (vertex_index < 0 || vertex_index >= poly.size()) return;
    const QPoint clamped(std::clamp(img_pos.x(), 0, std::max(0, image_.width() - 1)),
                         std::clamp(img_pos.y(), 0, std::max(0, image_.height() - 1)));
    poly[vertex_index] = clamped;
    update();
    emit panel_vertex_moved(panel_index, vertex_index, clamped);
}

void SheetOverlayCanvas::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || panels_.empty() || image_.isNull()) {
        QWidget::mousePressEvent(event);
        return;
    }
    const QPointF pos = event->position();
    double best_dist = 10.0;
    int hit_p = -1;
    int hit_v = -1;
    for (size_t pi = 0; pi < panels_.size(); ++pi) {
        const auto& poly = panels_[pi].polygon;
        for (int vi = 0; vi < poly.size(); ++vi) {
            const QPointF screen_pt(8.0 + poly[vi].x() * zoom_, 8.0 + poly[vi].y() * zoom_);
            const double d = std::hypot(pos.x() - screen_pt.x(), pos.y() - screen_pt.y());
            if (d <= best_dist) {
                best_dist = d;
                hit_p = static_cast<int>(pi);
                hit_v = vi;
            }
        }
    }
    if (hit_p >= 0) {
        drag_panel_ = hit_p;
        drag_vertex_ = hit_v;
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void SheetOverlayCanvas::mouseMoveEvent(QMouseEvent* event) {
    if (drag_panel_ < 0 || drag_vertex_ < 0 || image_.isNull() || zoom_ <= 0.0) {
        QWidget::mouseMoveEvent(event);
        return;
    }
    const QPointF pos = event->position();
    const QPoint img_pt(static_cast<int>(std::lround((pos.x() - 8.0) / zoom_)),
                        static_cast<int>(std::lround((pos.y() - 8.0) / zoom_)));
    move_panel_vertex(drag_panel_, drag_vertex_, img_pt);
    event->accept();
}

void SheetOverlayCanvas::mouseReleaseEvent(QMouseEvent* event) {
    if (drag_panel_ >= 0) {
        drag_panel_ = -1;
        drag_vertex_ = -1;
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void ImageCutterPanel::apply_panel_vertex_edit(int panel_index, int vertex_index, const QPoint& img_pos) {
    // Only mutate the edited panel; untouched siblings never re-run detection (#594).
    if (panel_index < 0 || static_cast<size_t>(panel_index) >= detected_panels_.size()) return;
    auto& poly = detected_panels_[static_cast<size_t>(panel_index)].polygon;
    if (vertex_index < 0 || vertex_index >= poly.size()) return;
    poly[vertex_index] = img_pos;
    edited_[source_key_] = open_page();
    recorded_ = false;
    emit config_changed();
}

}  // namespace rp::dashboard::extract
