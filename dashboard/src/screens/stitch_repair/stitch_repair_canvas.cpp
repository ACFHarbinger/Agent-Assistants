#include "stitch_repair_canvas.hpp"

#include "screens/stitch/repair_compare.hpp"

#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QTimer>

#include <algorithm>

namespace rp::dashboard::stitch_repair {

StitchRepairCanvas::StitchRepairCanvas(QWidget* parent) : QWidget(parent) {
  setObjectName(QStringLiteral("stitchRepairCanvas"));
  setMinimumSize(320, 240);
  setMouseTracking(true);
  blink_timer_ = new QTimer(this);
  blink_timer_->setInterval(400);
  connect(blink_timer_, &QTimer::timeout, this, [this] {
    blink_repair_ = !blink_repair_;
    update();
  });
}

void StitchRepairCanvas::set_pair(const QImage& original, const QImage& repair) {
  original_ = original.convertToFormat(QImage::Format_ARGB32);
  repair_ = repair.convertToFormat(QImage::Format_ARGB32);
  const int w = std::max(original_.width(), repair_.width());
  const int h = std::max(original_.height(), repair_.height());
  doc_.width = w;
  doc_.height = h;
  ensure_mask(doc_);
  swipe_x_ = w / 2;
  update();
}

void StitchRepairCanvas::set_mode(Mode mode) {
  mode_ = mode;
  if (mode_ == Mode::Blink) blink_timer_->start();
  else blink_timer_->stop();
  update();
}

void StitchRepairCanvas::set_tool(Tool tool) { tool_ = tool; }

void StitchRepairCanvas::set_brush_radius(int radius) { brush_radius_ = std::max(0, radius); }

void StitchRepairCanvas::set_swipe(int x) {
  swipe_x_ = x;
  update();
}

void StitchRepairCanvas::set_doc(const RepairDoc& doc) {
  doc_ = doc;
  ensure_mask(doc_);
  update();
}

void StitchRepairCanvas::place_seam_point(int x, int y) {
  add_seam_point(doc_, x, y);
  emit edited();
  update();
}

void StitchRepairCanvas::paint_mask_at(int x, int y) {
  paint_mask(doc_, x, y, brush_radius_, tool_ == Tool::Erase);
  emit edited();
  update();
}

QImage StitchRepairCanvas::loupe_image(int x, int y, int radius) const {
  const QImage src = composed();
  if (src.isNull()) return {};
  QRect crop(x - radius, y - radius, radius * 2 + 1, radius * 2 + 1);
  QImage out(crop.size(), QImage::Format_ARGB32);
  out.fill(Qt::transparent);
  const QRect common = src.rect().intersected(crop);
  if (!common.isEmpty()) {
    QPainter p(&out);
    p.drawImage(common.topLeft() - crop.topLeft(), src, common);
  }
  return out;
}

QPoint StitchRepairCanvas::image_pos(const QPoint& widget_pos) const {
  const QImage src = composed();
  if (src.isNull() || width() <= 0 || height() <= 0) return widget_pos;
  const double sx = static_cast<double>(src.width()) / width();
  const double sy = static_cast<double>(src.height()) / height();
  return QPoint(static_cast<int>(widget_pos.x() * sx), static_cast<int>(widget_pos.y() * sy));
}

QImage StitchRepairCanvas::composed() const {
  const QSize size(std::max(original_.width(), repair_.width()),
                   std::max(original_.height(), repair_.height()));
  if (size.isEmpty()) return {};
  QImage out(size, QImage::Format_ARGB32);
  out.fill(Qt::black);
  QPainter p(&out);
  auto draw = [&](const QImage& img) {
    if (!img.isNull()) p.drawImage(0, 0, img);
  };
  switch (mode_) {
    case Mode::Original:
      draw(original_);
      break;
    case Mode::Repair:
      draw(repair_);
      break;
    case Mode::Swipe: {
      draw(original_);
      p.setClipRect(swipe_x_, 0, size.width() - swipe_x_, size.height());
      draw(repair_);
      p.setClipping(false);
      p.setPen(QPen(QColor(255, 220, 0), 1));
      p.drawLine(swipe_x_, 0, swipe_x_, size.height());
      break;
    }
    case Mode::Blink:
      draw(blink_repair_ ? repair_ : original_);
      break;
    case Mode::Difference: {
      draw(original_);
      QImage diff(size, QImage::Format_ARGB32);
      diff.fill(Qt::transparent);
      const int w = std::min({original_.width(), repair_.width(), size.width()});
      const int h = std::min({original_.height(), repair_.height(), size.height()});
      for (int y = 0; y < h; ++y) {
        auto* row = reinterpret_cast<QRgb*>(diff.scanLine(y));
        for (int x = 0; x < w; ++x) {
          const QRgb a = original_.pixel(x, y);
          const QRgb b = repair_.pixel(x, y);
          const int d = std::min(255, std::abs(qRed(a) - qRed(b)) + std::abs(qGreen(a) - qGreen(b)) +
                                          std::abs(qBlue(a) - qBlue(b)));
          row[x] = qRgba(d, d, d, 255);
        }
      }
      p.drawImage(0, 0, diff);
      break;
    }
    case Mode::Residual: {
      if (!original_.isNull() && !repair_.isNull()) {
        p.drawImage(0, 0, rp::dashboard::stitch::repair::edge_change(original_, repair_));
      }
      break;
    }
  }
  p.end();
  return out;
}

void StitchRepairCanvas::apply_stroke(const QPoint& image_pt) {
  if (tool_ == Tool::Seam) {
    add_seam_point(doc_, image_pt.x(), image_pt.y());
  } else {
    paint_mask(doc_, image_pt.x(), image_pt.y(), brush_radius_, tool_ == Tool::Erase);
  }
  emit edited();
  update();
}

void StitchRepairCanvas::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.fillRect(rect(), QColor(20, 20, 24));
  const QImage src = composed();
  if (!src.isNull()) p.drawImage(rect(), src);
  if (doc_.width > 0 && doc_.height > 0 && width() > 0 && height() > 0) {
    const double sx = static_cast<double>(width()) / doc_.width;
    const double sy = static_cast<double>(height()) / doc_.height;
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 220, 220, 70));
    for (int y = 0; y < doc_.height; ++y) {
      for (int x = 0; x < doc_.width; ++x) {
        if (!doc_.mask[static_cast<size_t>(y) * static_cast<size_t>(doc_.width) +
                       static_cast<size_t>(x)]) {
          continue;
        }
        p.drawRect(QRectF(x * sx, y * sy, std::max(1.0, sx), std::max(1.0, sy)));
      }
    }
    if (doc_.seam.size() >= 1) {
      p.setBrush(Qt::NoBrush);
      p.setPen(QPen(QColor(255, 210, 40), 2));
      for (size_t i = 1; i < doc_.seam.size(); ++i) {
        p.drawLine(QPointF(doc_.seam[i - 1].x * sx, doc_.seam[i - 1].y * sy),
                   QPointF(doc_.seam[i].x * sx, doc_.seam[i].y * sy));
      }
      p.setBrush(QColor(255, 210, 40));
      for (const Point& pt : doc_.seam) {
        p.drawEllipse(QPointF(pt.x * sx, pt.y * sy), 3, 3);
      }
    }
  }
}

void StitchRepairCanvas::mousePressEvent(QMouseEvent* event) {
  if (event->button() != Qt::LeftButton) return;
  drawing_ = true;
  apply_stroke(image_pos(event->pos()));
}

void StitchRepairCanvas::mouseMoveEvent(QMouseEvent* event) {
  const QPoint ip = image_pos(event->pos());
  emit hover_pixel(ip.x(), ip.y());
  if (drawing_ && tool_ != Tool::Seam) apply_stroke(ip);
}

void StitchRepairCanvas::mouseReleaseEvent(QMouseEvent* event) {
  if (event->button() == Qt::LeftButton) drawing_ = false;
}

}  // namespace rp::dashboard::stitch_repair
