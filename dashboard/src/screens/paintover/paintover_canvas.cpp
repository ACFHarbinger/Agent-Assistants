#include "paintover_canvas.hpp"

#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>

#include <algorithm>

namespace rp::dashboard::paintover {

PaintoverCanvas::PaintoverCanvas(QWidget* parent) : QWidget(parent) {
  setObjectName(QStringLiteral("paintoverCanvas"));
  setMinimumSize(320, 240);
  setMouseTracking(true);
}

void PaintoverCanvas::set_still(const QImage& still) {
  still_ = still.convertToFormat(QImage::Format_ARGB32);
  doc_.width = still_.width();
  doc_.height = still_.height();
  ensure_layer(doc_);
  update();
}

void PaintoverCanvas::set_doc(const PaintDoc& doc) {
  doc_ = doc;
  ensure_layer(doc_);
  if (layer_index_ >= static_cast<int>(doc_.layers.size())) layer_index_ = 0;
  update();
}

void PaintoverCanvas::set_layer_index(int index) {
  if (index < 0) index = 0;
  if (!doc_.layers.empty() && index >= static_cast<int>(doc_.layers.size())) {
    index = static_cast<int>(doc_.layers.size()) - 1;
  }
  layer_index_ = index;
}

void PaintoverCanvas::set_brush_radius(int radius) { brush_radius_ = std::max(0, radius); }

void PaintoverCanvas::set_brush_color(const QColor& color) { brush_color_ = color; }

void PaintoverCanvas::set_erase(bool erase) { erase_ = erase; }

void PaintoverCanvas::begin_stroke_at(int x, int y) {
  begin_stroke(doc_, layer_index_, brush_color_.name(QColor::HexRgb).toStdString(),
               brush_radius_, erase_);
  add_stroke_point(doc_, layer_index_, x, y);
  emit edited();
  update();
}

void PaintoverCanvas::paint_at(int x, int y) {
  add_stroke_point(doc_, layer_index_, x, y);
  emit edited();
  update();
}

QPoint PaintoverCanvas::image_pos(const QPoint& widget_pos) const {
  if (doc_.width <= 0 || doc_.height <= 0 || width() <= 0 || height() <= 0) return widget_pos;
  const double sx = static_cast<double>(doc_.width) / width();
  const double sy = static_cast<double>(doc_.height) / height();
  return QPoint(static_cast<int>(widget_pos.x() * sx), static_cast<int>(widget_pos.y() * sy));
}

QColor PaintoverCanvas::parse_color(const std::string& color) const {
  const QColor parsed(QString::fromStdString(color));
  return parsed.isValid() ? parsed : brush_color_;
}

QImage PaintoverCanvas::composed() const {
  if (doc_.width <= 0 || doc_.height <= 0) return still_;
  QImage out(doc_.width, doc_.height, QImage::Format_ARGB32);
  out.fill(Qt::black);
  QPainter p(&out);
  if (!still_.isNull()) p.drawImage(0, 0, still_);
  for (const Layer& layer : doc_.layers) {
    if (!layer.visible) continue;
    p.setOpacity(std::clamp(layer.opacity, 0.0, 1.0));
    for (const Stroke& stroke : layer.strokes) {
      const QColor color = stroke.erase ? QColor(0, 0, 0, 0) : parse_color(stroke.color);
      p.setPen(Qt::NoPen);
      p.setBrush(stroke.erase ? QColor(20, 20, 24, 180) : color);
      const int radius = std::max(0, stroke.radius);
      for (const Point& point : stroke.points) {
        p.drawEllipse(QPoint(point.x, point.y), radius, radius);
      }
    }
  }
  p.end();
  return out;
}

void PaintoverCanvas::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.fillRect(rect(), QColor(20, 20, 24));
  const QImage src = composed();
  if (!src.isNull()) p.drawImage(rect(), src);
}

void PaintoverCanvas::mousePressEvent(QMouseEvent* event) {
  if (event->button() != Qt::LeftButton) return;
  drawing_ = true;
  const QPoint ip = image_pos(event->pos());
  begin_stroke_at(ip.x(), ip.y());
}

void PaintoverCanvas::mouseMoveEvent(QMouseEvent* event) {
  const QPoint ip = image_pos(event->pos());
  emit hover_pixel(ip.x(), ip.y());
  if (drawing_) paint_at(ip.x(), ip.y());
}

void PaintoverCanvas::mouseReleaseEvent(QMouseEvent* event) {
  if (event->button() == Qt::LeftButton) drawing_ = false;
}

}  // namespace rp::dashboard::paintover
