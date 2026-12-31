#include "best_of_four_compare.hpp"
#include "ui/theme/theme_colors.hpp"

#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <cstring>

namespace rp::dashboard::blind {

namespace {

const QColor kBackdrop(18, 18, 22);

inspect::Img to_img(const QImage& image) {
  inspect::Img out;
  if (image.isNull()) return out;
  const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
  out.width = rgba.width();
  out.height = rgba.height();
  const std::size_t row = static_cast<std::size_t>(out.width) * 4;
  out.data.resize(row * static_cast<std::size_t>(out.height));
  for (int y = 0; y < out.height; ++y) {
    std::memcpy(out.data.data() + row * static_cast<std::size_t>(y), rgba.constScanLine(y), row);
  }
  return out;
}

QImage to_image(const inspect::Img& img) {
  if (img.width <= 0 || img.height <= 0) return {};
  return QImage(img.data.data(), img.width, img.height, img.width * 4, QImage::Format_RGBA8888).copy();
}

}  // namespace

// Draws the current mode and turns mouse input into pan, zoom and the loupe point.
class FourCompare::Canvas : public QWidget {
 public:
  explicit Canvas(FourCompare* owner) : QWidget(owner), owner_(owner) {
    setObjectName("fourCanvas");
    setMouseTracking(true);
    setMinimumSize(320, 240);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setCursor(Qt::CrossCursor);
  }

 protected:
  void paintEvent(QPaintEvent*) override {
    QPainter painter(this);
    owner_->paint_canvas(painter, size());
  }

  void resizeEvent(QResizeEvent* event) override {
    QWidget::resizeEvent(event);
    if (!owner_->user_view_) owner_->fit();
  }

  void wheelEvent(QWheelEvent* event) override {
    owner_->zoom_view(inspect::wheel_factor(-event->angleDelta().y()), in_pane(event->position()));
    event->accept();
  }

  void mousePressEvent(QMouseEvent* event) override {
    if (event->button() == Qt::LeftButton) drag_ = event->position();
  }

  void mouseReleaseEvent(QMouseEvent* event) override {
    if (event->button() == Qt::LeftButton) drag_.reset();
  }

  void mouseMoveEvent(QMouseEvent* event) override {
    if (drag_) {
      owner_->pan_view(event->position() - *drag_);
      drag_ = event->position();
    }
    const QPointF at = in_pane(event->position());
    const auto [x, y] = inspect::screen_to_image(owner_->view_, at.x(), at.y());
    const QImage& a = owner_->image_a();
    if (x >= 0 && y >= 0 && x < a.width() && y < a.height()) {
      owner_->set_loupe(QPoint(x, y));
    } else {
      owner_->set_loupe(std::nullopt);
    }
  }

 private:
  QPointF in_pane(QPointF point) const {
    const int pane = owner_->pane_size().width();
    if (owner_->mode_ == inspect::Mode::Side && point.x() >= pane) point.rx() -= pane;
    return point;
  }

  FourCompare* owner_;
  std::optional<QPointF> drag_;
};

FourCompare::FourCompare(QWidget* parent) : QWidget(parent) {
  auto* layout = new QHBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  auto* main = new QVBoxLayout();
  canvas_ = new Canvas(this);
  main->addWidget(canvas_, 1);

  swipe_row_ = new QWidget(this);
  auto* swipe = new QHBoxLayout(swipe_row_);
  swipe->setContentsMargins(0, 0, 0, 0);
  swipe->addWidget(new QLabel("Swipe", swipe_row_));
  swipe_slider_ = new QSlider(Qt::Horizontal, swipe_row_);
  swipe_slider_->setObjectName("fourSwipe");
  swipe_slider_->setRange(0, 1000);
  swipe_slider_->setValue(500);
  swipe->addWidget(swipe_slider_, 1);
  swipe_row_->hide();
  main->addWidget(swipe_row_);
  layout->addLayout(main, 1);

  auto* side = new QVBoxLayout();
  for (int index = 0; index < 2; ++index) {
    loupe_captions_[index] = new QLabel(this);
    loupe_labels_[index] = new QLabel(this);
    loupe_labels_[index]->setFixedSize(kLoupeSpan * kLoupeScale, kLoupeSpan * kLoupeScale);
    ui::set_boxed_tone(loupe_labels_[index], "muted");
    side->addWidget(loupe_captions_[index]);
    side->addWidget(loupe_labels_[index]);
  }
  auto* hint = new QLabel("Point at a detail to magnify it. Wheel zooms, drag pans.", this);
  hint->setWordWrap(true);
  hint->setFixedWidth(kLoupeSpan * kLoupeScale);
  side->addWidget(hint);
  auto* fit_button = new QPushButton("Fit", this);
  auto* actual_button = new QPushButton("Native size", this);
  side->addWidget(fit_button);
  side->addWidget(actual_button);
  side->addStretch(1);
  layout->addLayout(side);

  connect(fit_button, &QPushButton::clicked, this, &FourCompare::fit);
  connect(actual_button, &QPushButton::clicked, this, &FourCompare::actual_size);
  connect(swipe_slider_, &QSlider::valueChanged, this,
          [this](int value) { set_swipe_ratio(value / 1000.0); });
  blink_timer_.setInterval(inspect::kBlinkIntervalDefaultMs);
  connect(&blink_timer_, &QTimer::timeout, this, [this] { set_blink_shows_b(!blink_shows_b_); });
  refresh();
}

void FourCompare::clear() {
  for (auto& image : images_) image = QImage();
  user_view_ = false;
  loupe_point_.reset();
  refresh();
  show_loupe();
}

void FourCompare::set_image(int slot, const QImage& image) {
  if (slot < 1 || slot > 4) return;
  images_[slot - 1] = image;
  refresh();
  if (!user_view_) fit();
  show_loupe();
}

void FourCompare::set_mode(inspect::Mode mode) {
  mode_ = mode;
  blink_shows_b_ = false;
  swipe_row_->setVisible(mode == inspect::Mode::Swipe);
  refresh();
  sync_blink();
  if (!user_view_) fit();
}

void FourCompare::set_pair(int slot_a, int slot_b) {
  if (slot_a < 1 || slot_a > 4 || slot_b < 1 || slot_b > 4) return;
  slot_a_ = slot_a;
  slot_b_ = slot_b;
  refresh();
  if (!user_view_) fit();
  show_loupe();
}

void FourCompare::set_blink_shows_b(bool show_b) {
  blink_shows_b_ = show_b;
  refresh();
}

void FourCompare::set_swipe_ratio(double ratio) {
  swipe_ratio_ = std::clamp(ratio, 0.0, 1.0);
  {
    const QSignalBlocker block(swipe_slider_);
    swipe_slider_->setValue(static_cast<int>(swipe_ratio_ * 1000 + 0.5));
  }
  refresh();
}

QSize FourCompare::pane_size() const {
  QSize size = canvas_->size();
  if (mode_ == inspect::Mode::Side) size.setWidth(size.width() / 2);
  return size;
}

void FourCompare::refresh() {
  const QImage& a = image_a();
  const QImage& b = image_b();
  if (a.isNull() || b.isNull()) {
    picture_ = QImage();
  } else {
    switch (mode_) {
      case inspect::Mode::Swipe:
        picture_ = to_image(inspect::compose_swipe(to_img(a), to_img(b), swipe_ratio_));
        break;
      case inspect::Mode::Blink:
        picture_ = to_image(inspect::compose_blink(to_img(a), to_img(b), blink_shows_b_));
        break;
      case inspect::Mode::Diff:
        picture_ = to_image(inspect::compose_diff(to_img(a), to_img(b), kDiffGain));
        break;
      default:
        picture_ = a;
        break;
    }
  }
  canvas_->update();
}

void FourCompare::sync_blink() {
  if (mode_ == inspect::Mode::Blink && isVisible()) {
    if (!blink_timer_.isActive()) blink_timer_.start();
  } else {
    blink_timer_.stop();
  }
}

void FourCompare::showEvent(QShowEvent* event) {
  QWidget::showEvent(event);
  sync_blink();
}

void FourCompare::hideEvent(QHideEvent* event) {
  QWidget::hideEvent(event);
  blink_timer_.stop();
}

void FourCompare::zoom_view(double factor, QPointF at) {
  view_ = inspect::zoom_at(view_, factor, at.x(), at.y());
  user_view_ = true;
  canvas_->update();
}

void FourCompare::pan_view(QPointF delta) {
  view_ = inspect::pan_by(view_, delta.x(), delta.y());
  user_view_ = true;
  canvas_->update();
}

void FourCompare::fit() {
  user_view_ = false;
  const QSize pane = pane_size();
  view_ = inspect::fit_view(pane.width(), pane.height(), image_a().width(), image_a().height());
  canvas_->update();
}

void FourCompare::actual_size() {
  user_view_ = true;
  const QSize pane = pane_size();
  const auto native = inspect::actual_view(pane.width(), pane.height(), image_a().width(), image_a().height());
  // The pane is in device-independent units. Match a source pixel to a physical display pixel.
  view_ = inspect::zoom_at(native, 1.0 / canvas_->devicePixelRatioF(), pane.width() / 2.0, pane.height() / 2.0);
  canvas_->update();
}

void FourCompare::set_loupe(std::optional<QPoint> pixel) {
  loupe_point_ = pixel;
  show_loupe();
}

QImage FourCompare::loupe(int side) const {
  const QImage& a = image_a();
  const QImage& image = side == 0 ? a : image_b();
  if (!loupe_point_ || a.isNull() || image.isNull()) return {};
  QPoint at = *loupe_point_;
  if (image.size() != a.size()) {
    at = QPoint(static_cast<int>(static_cast<qint64>(at.x()) * image.width() / a.width()),
                static_cast<int>(static_cast<qint64>(at.y()) * image.height() / a.height()));
  }
  return image.copy(at.x() - kLoupeSpan / 2, at.y() - kLoupeSpan / 2, kLoupeSpan, kLoupeSpan);
}

void FourCompare::show_loupe() {
  for (int index = 0; index < 2; ++index) {
    loupe_captions_[index]->setText(
        QString("Candidate %1, native pixels %2x").arg(index == 0 ? slot_a_ : slot_b_).arg(kLoupeScale));
    const QImage crop = loupe(index);
    if (crop.isNull()) {
      loupe_labels_[index]->clear();
    } else {
      loupe_labels_[index]->setPixmap(QPixmap::fromImage(
          crop.scaled(kLoupeSpan * kLoupeScale, kLoupeSpan * kLoupeScale, Qt::IgnoreAspectRatio,
                      Qt::FastTransformation)));
    }
  }
}

void FourCompare::paint_canvas(QPainter& painter, const QSize& size) const {
  painter.fillRect(QRect(QPoint(), size), kBackdrop);
  const QImage& a = image_a();
  if (a.isNull() || image_b().isNull()) {
    painter.setPen(Qt::lightGray);
    painter.drawText(QRect(QPoint(), size), Qt::AlignCenter, "Waiting for both images");
    return;
  }
  // Below native size the image is smoothed; at and above it every source pixel stays a square.
  painter.setRenderHint(QPainter::SmoothPixmapTransform, view_.zoom * canvas_->devicePixelRatioF() < 1.0);
  const QRectF target(view_.x, view_.y, a.width() * view_.zoom, a.height() * view_.zoom);
  auto draw = [&](const QImage& image, int left, int width, const QString& label) {
    painter.save();
    painter.setClipRect(left, 0, width, size.height());
    painter.drawImage(target.translated(left, 0), image);
    painter.setPen(Qt::white);
    painter.drawText(QRect(left + 6, 4, width - 12, 20), Qt::AlignLeft | Qt::AlignVCenter, label);
    painter.restore();
  };
  if (mode_ == inspect::Mode::Side) {
    const int pane = pane_size().width();
    draw(a, 0, pane, QString::number(slot_a_));
    draw(image_b(), pane, size.width() - pane, QString::number(slot_b_));
    painter.setPen(Qt::darkGray);
    painter.drawLine(pane, 0, pane, size.height());
    return;
  }
  QString label;
  switch (mode_) {
    case inspect::Mode::Blink:
      label = QString::number(blink_shows_b_ ? slot_b_ : slot_a_);
      break;
    case inspect::Mode::Swipe:
      label = QString("%1 | %2").arg(slot_a_).arg(slot_b_);
      break;
    default:
      label = QString("Difference between %1 and %2").arg(slot_a_).arg(slot_b_);
      break;
  }
  draw(picture_, 0, size.width(), label);
}

}  // namespace rp::dashboard::blind
