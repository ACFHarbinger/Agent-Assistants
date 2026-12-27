#include "task_image_window.hpp"

#include <QApplication>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QShortcut>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

#include "task_image_loader.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard::tasks::detail_tasks_screen {
namespace {

// Keep one implicitly shared QImage. Crop in source coordinates when painting
// so e.g. 800% on a panorama never allocates an 8x panorama.
class ImageCanvas final : public QWidget {
 public:
  ImageCanvas(QLabel* percent, QWidget* parent) : QWidget(parent), percent_(percent) {
    setObjectName("taskImageCanvas");
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName(tr("Image detail"));
    setAccessibleDescription(tr("Scroll to zoom, drag to pan. Double-click to switch between Fit and 100%."));
  }

  void display(const QImage& image, QPointF interest) {
    image_ = image;
    loading_ = false;
    if (image_.isNull()) {
      update();
      return;
    }
    center_ = QPointF(image.width() * interest.x(), image.height() * interest.y());
    // Start larger files at native resolution on the part the user clicked.
    // Small images still fill the available space.
    fitting_ = fitZoom() >= 1;
    refresh();
  }

  void fit() {
    fitting_ = true;
    refresh();
  }

  void zoomBy(double multiplier) { zoomAt(zoom_ * multiplier, midpoint()); }

  void actualSize() { zoomAt(1, midpoint()); }

 protected:
  void paintEvent(QPaintEvent*) override {
    QPainter painter(this);
    painter.fillRect(rect(), Qt::black);
    if (image_.isNull()) {
      painter.setPen(Qt::white);
      painter.drawText(rect(), Qt::AlignCenter, loading_ ? tr("Loading image…")
                                                        : tr("This image could not be read."));
      return;
    }

    const double dpr = devicePixelRatioF();
    const double scale = zoom_ / dpr;
    QPointF origin = midpoint() - center_ * scale;
    // Snap to screen pixels for sharp inspection, also at fractional desktop scaling.
    origin = QPointF(std::round(origin.x() * dpr), std::round(origin.y() * dpr)) / dpr;
    const QRectF target(origin, QSizeF(image_.size()) * scale);
    const QRectF visible = target.intersected(QRectF(rect()));
    const QRectF source((visible.topLeft() - origin) / scale, visible.size() / scale);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, zoom_ < 1);
    painter.drawImage(visible, image_, source);
  }

  void resizeEvent(QResizeEvent*) override { refresh(); }

  void wheelEvent(QWheelEvent* event) override {
    const double steps = event->pixelDelta().y() ? event->pixelDelta().y() / 120.0
                                                : event->angleDelta().y() / 120.0;
    if (!steps) return;
    zoomAt(zoom_ * std::pow(1.25, steps), event->position());
    event->accept();
  }

  bool event(QEvent* event) override {
    if (event->type() == QEvent::NativeGesture) {
      auto* gesture = static_cast<QNativeGestureEvent*>(event);
      if (gesture->gestureType() == Qt::ZoomNativeGesture) {
        zoomAt(zoom_ * (1 + gesture->value()), gesture->position());
        return true;
      }
    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    if (event->type() == QEvent::DevicePixelRatioChange) refresh();
#endif
    return QWidget::event(event);
  }

  void mouseDoubleClickEvent(QMouseEvent* event) override {
    if (event->button() != Qt::LeftButton || image_.isNull()) return;
    if (fitting_) {
      center_ += (event->position() - midpoint()) * (devicePixelRatioF() / zoom_);
      actualSize();
    } else {
      fit();
    }
  }

  void mousePressEvent(QMouseEvent* event) override {
    if (event->button() != Qt::LeftButton || !canPan()) return;
    last_ = event->position();
    dragging_ = true;
    setCursor(Qt::ClosedHandCursor);
  }

  void mouseMoveEvent(QMouseEvent* event) override {
    if (!dragging_ || !(event->buttons() & Qt::LeftButton)) return;
    center_ += (last_ - event->position()) * (devicePixelRatioF() / zoom_);
    last_ = event->position();
    refresh();
  }

  void mouseReleaseEvent(QMouseEvent* event) override {
    if (event->button() != Qt::LeftButton) return;
    dragging_ = false;
    refresh();
  }

  void keyPressEvent(QKeyEvent* event) override {
    const double step = 60 * devicePixelRatioF() / zoom_;
    switch (event->key()) {
      case Qt::Key_Left: center_.rx() -= step; break;
      case Qt::Key_Right: center_.rx() += step; break;
      case Qt::Key_Up: center_.ry() -= step; break;
      case Qt::Key_Down: center_.ry() += step; break;
      default: return QWidget::keyPressEvent(event);
    }
    refresh();
  }

 private:
  QPointF midpoint() const { return QPointF(width() / 2.0, height() / 2.0); }

  double fitZoom() const {
    return devicePixelRatioF() * std::min(double(width()) / image_.width(),
                                          double(height()) / image_.height());
  }

  bool canPan() const { return !image_.isNull() && zoom_ > fitZoom() + 1e-8; }

  void zoomAt(double value, const QPointF& point) {
    if (image_.isNull() || size().isEmpty()) return;
    const double next = std::clamp(value, std::min(0.01, fitZoom()), std::max(32.0, fitZoom()));
    // Preserve the pixel under the pointer until the edge of the image is reached.
    center_ += (point - midpoint()) * (devicePixelRatioF() * (1 / zoom_ - 1 / next));
    zoom_ = next;
    fitting_ = false;
    refresh();
  }

  void refresh() {
    if (image_.isNull() || width() <= 0 || height() <= 0) return;
    if (fitting_) zoom_ = fitZoom();
    const auto clamp = [](double position, double extent, double viewport) {
      const double margin = std::min(extent, viewport) / 2;
      return std::clamp(position, margin, extent - margin);
    };
    center_.setX(clamp(center_.x(), image_.width(), width() * devicePixelRatioF() / zoom_));
    center_.setY(clamp(center_.y(), image_.height(), height() * devicePixelRatioF() / zoom_));
    if (!canPan()) dragging_ = false;
    setCursor(dragging_ ? Qt::ClosedHandCursor : canPan() ? Qt::OpenHandCursor : Qt::ArrowCursor);
    percent_->setText(QString::number(zoom_ * 100, 'f', zoom_ < 0.1 ? 1 : 0) + "%");
    update();
  }

  QImage image_;
  QLabel* percent_;
  QPointF center_;
  QPointF last_;
  double zoom_ = 1;
  bool fitting_ = false;
  bool dragging_ = false;
  bool loading_ = true;
};

}  // namespace

// The task list drops its thumbnail requests on reload. An independent loader
// outlives each window, so closing never waits for a large decode to finish.
TaskImageLoader* viewer_images() {
  static QPointer<TaskImageLoader> images;
  if (!images) images = new TaskImageLoader(QCoreApplication::instance());
  return images;
}

TaskImageWindow::TaskImageWindow(const QString& path, const QString& label, QPointF interest,
                                 QWidget* parent)
    : QWidget(parent, Qt::Window) {
  setAttribute(Qt::WA_DeleteOnClose);
  setObjectName("taskImageWindow");
  setWindowTitle(label.isEmpty() ? QFileInfo(path).fileName() : label);
  if (parent) setScreen(parent->screen());
  const QSize available = screen() ? screen()->availableSize() : QSize(1280, 800);
  resize(available * 0.9);

  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);
  auto* toolbar = new QHBoxLayout;
  ui::theme_gaps(this, toolbar, nullptr, {"space_lg", "space_sm"});
  auto* dimensions = new QLabel(this);
  dimensions->setObjectName("taskImageDimensions");
  auto* percent = new QLabel(this);
  percent->setObjectName("taskImageZoom");
  percent->setAlignment(Qt::AlignCenter);
  percent->setMinimumWidth(percent->fontMetrics().horizontalAdvance("3200%") + 12);
  percent->setToolTip(tr("Scroll to zoom, drag to pan. Double-click to switch between Fit and 100%."));
  auto* canvas = new ImageCanvas(percent, this);
  auto* zoom = new QWidget(this);
  auto* actions = new QHBoxLayout(zoom);
  actions->setContentsMargins(0, 0, 0, 0);
  zoom->setEnabled(false);

  auto button = [this, canvas](QHBoxLayout* row, const QString& text, const char* name,
                       const QString& tip, auto handler) {
    auto* b = new QPushButton(text, this);
    b->setObjectName(name);
    b->setAccessibleName(tip);
    b->setToolTip(tip);
    row->addWidget(b);
    connect(b, &QPushButton::clicked, this, [canvas, handler] {
      canvas->setFocus();
      handler();
    });
    return b;
  };
  auto* smaller = button(actions, tr("−"), "taskZoomOut", tr("Zoom out (−)"),
                         [canvas] { canvas->zoomBy(0.8); });
  actions->addWidget(percent);
  auto* larger = button(actions, tr("+"), "taskZoomIn", tr("Zoom in (+)"),
                        [canvas] { canvas->zoomBy(1.25); });
  auto* fit = button(actions, tr("Fit"), "taskFit", tr("Fit to window (0)"),
                     [canvas] { canvas->fit(); });
  auto* actual = button(actions, tr("1:1"), "taskActualSize", tr("Actual pixels (1)"),
                        [canvas] { canvas->actualSize(); });
  toolbar->addWidget(dimensions);
  toolbar->addStretch();
  toolbar->addWidget(zoom);
  toolbar->addStretch();
  auto* full = button(toolbar, tr("Full screen"), "taskFullScreen", tr("Toggle full screen (F11)"),
                      [this] { setWindowState(windowState() ^ Qt::WindowFullScreen); });
  connect(full, &QPushButton::clicked, this, [this, full] {
    full->setText(isFullScreen() ? tr("Exit full screen") : tr("Full screen"));
  });
  auto* close_view = button(toolbar, tr("Close"), "taskClose", tr("Close (Esc)"),
                            [this] { close(); });
  layout->addLayout(toolbar);
  layout->addWidget(canvas, 1);
  canvas->setFocus();

  auto shortcuts = [this](QPushButton* b, std::initializer_list<QKeySequence> keys) {
    for (const auto& key : keys) connect(new QShortcut(key, this), &QShortcut::activated,
                                         b, &QPushButton::click);
  };
  shortcuts(smaller, {Qt::Key_Minus, QKeySequence::ZoomOut});
  shortcuts(larger, {Qt::Key_Plus, Qt::Key_Equal, QKeySequence::ZoomIn});
  shortcuts(fit, {Qt::Key_0});
  shortcuts(actual, {Qt::Key_1});
  shortcuts(full, {Qt::Key_F11});
  shortcuts(close_view, {Qt::Key_Escape});

  // An invalid bound requests original pixels, regardless of monitor dimensions.
  viewer_images()->request(path, QSize(), this, [=](const QImage& image) {
    if (!image.isNull()) {
      dimensions->setText(tr("%1 × %2 px").arg(image.width()).arg(image.height()));
      zoom->setEnabled(true);
    }
    canvas->display(image, interest);
  });
}

}  // namespace rp::dashboard::tasks::detail_tasks_screen
