#include "app/background_canvas.hpp"

#include <QFileInfo>
#include <QImageReader>
#include <QPaintEvent>
#include <QPainter>

#include <algorithm>

namespace rp::dashboard {

BackgroundCanvas::BackgroundCanvas(QWidget* parent) : QWidget(parent) {
  setObjectName(QStringLiteral("backgroundCanvas"));
}

bool BackgroundCanvas::set_background(bool enabled, const BackgroundLayer& layer,
                                      const QColor& window_bg) {
  window_bg_ = window_bg;
  layer_ = layer;
  error_.clear();
  const QString path = QString::fromStdString(layer.path);
  if (!enabled || path.isEmpty()) {
    active_ = false;
  } else if (path == path_ && !image_.isNull()) {
    active_ = true;
  } else {
    active_ = load(path);
  }
  scaled_size_ = QSize();
  update();
  return active_;
}

bool BackgroundCanvas::load(const QString& path) {
  path_ = path;
  image_ = QImage();
  const QFileInfo info(path);
  if (!info.isAbsolute() || !info.isFile()) {
    error_ = tr("Background image not found: %1").arg(path);
    return false;
  }
  QImageReader reader(path);
  reader.setAutoTransform(true);
  const QSize size = reader.size();
  if (size.isValid() && std::max(size.width(), size.height()) > kMaxImageSide) {
    reader.setScaledSize(size.scaled(kMaxImageSide, kMaxImageSide, Qt::KeepAspectRatio));
  }
  image_ = reader.read();
  if (image_.isNull()) {
    error_ = tr("Background image could not be read: %1").arg(path);
    return false;
  }
  return true;
}

void BackgroundCanvas::resizeEvent(QResizeEvent* event) {
  scaled_size_ = QSize();
  QWidget::resizeEvent(event);
}

const QPixmap& BackgroundCanvas::scaled_for_size() {
  const qreal dpr = devicePixelRatioF();
  if (scaled_size_ == size() && scaled_fit_ == layer_.fit && qFuzzyCompare(scaled_dpr_, dpr)) {
    return scaled_;
  }
  scaled_size_ = size();
  scaled_fit_ = layer_.fit;
  scaled_dpr_ = dpr;
  const QSize target = (QSizeF(size()) * dpr).toSize();
  QImage scaled;
  switch (layer_.fit) {
    case BackgroundFit::Fill:
      scaled = image_.scaled(target, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
      break;
    case BackgroundFit::Fit:
      scaled = image_.scaled(target, Qt::KeepAspectRatio, Qt::SmoothTransformation);
      break;
    case BackgroundFit::Stretch:
      scaled = image_.scaled(target, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
      break;
    case BackgroundFit::Tile:
    case BackgroundFit::Center:
      scaled = image_;
      break;
  }
  scaled_ = QPixmap::fromImage(scaled);
  // Tile and center draw one image pixel per device-independent pixel.
  scaled_.setDevicePixelRatio(layer_.fit == BackgroundFit::Tile || layer_.fit == BackgroundFit::Center
                                  ? 1.0
                                  : dpr);
  return scaled_;
}

void BackgroundCanvas::paintEvent(QPaintEvent* event) {
  QPainter painter(this);
  painter.fillRect(event->rect(), window_bg_);
  if (!active_) return;
  const QPixmap& pixmap = scaled_for_size();
  const QSizeF logical = pixmap.deviceIndependentSize();
  painter.setOpacity(std::clamp(layer_.opacity, 10, 100) / 100.0);
  if (layer_.fit == BackgroundFit::Tile) {
    painter.drawTiledPixmap(rect(), pixmap);
  } else {
    const QPointF origin((width() - logical.width()) / 2.0, (height() - logical.height()) / 2.0);
    painter.drawPixmap(origin, pixmap);
  }
  painter.setOpacity(1.0);
  const int dim = std::clamp(layer_.dim, 0, 90);
  if (dim > 0) {
    QColor veil = window_bg_;
    veil.setAlphaF(dim / 100.0);
    painter.fillRect(rect(), veil);
  }
}

}  // namespace rp::dashboard
