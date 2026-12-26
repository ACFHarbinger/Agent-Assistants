#include "library_viewer.hpp"

#include "private_catalog_controls.hpp"

#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QEvent>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QShortcut>
#include <QTransform>
#include <QWheelEvent>

#include <algorithm>
#include <utility>

namespace rp::dashboard::private_catalog {
namespace {

constexpr double kZoomStep = 0.1;

// Native resolution, with the same byte and pixel limits as the catalog thumbnails.
QImage full_image(const QByteArray& bytes) {
  if (bytes.isEmpty() || bytes.size() > 24 * 1024 * 1024) return {};
  QBuffer buffer;
  buffer.setData(bytes);
  if (!buffer.open(QIODevice::ReadOnly)) return {};
  QImageReader reader(&buffer);
  const auto format = reader.format().toLower();
  if (format != "png" && format != "jpeg") return {};
  const auto size = reader.size();
  if (size.isEmpty() || size.width() > 16384 || size.height() > 16384 ||
      qint64(size.width()) * size.height() > 64 * 1024 * 1024) return {};
  reader.setAutoTransform(true);
  return reader.read();
}

QImage scaled_image(QImage image, int rotation, const QSize& size) {
  if (rotation) image = image.transformed(QTransform().rotate(rotation));
  if (size != image.size()) image = image.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
  // The format of a pixmap, so the GUI thread does not convert a large image.
  return image.convertToFormat(image.hasAlphaChannel() ? QImage::Format_ARGB32_Premultiplied
                                                       : QImage::Format_RGB32);
}

}  // namespace

LibraryViewer::LibraryViewer(CatalogWorkspace::Fetch fetch, QList<LibraryViewItem> items, int index,
                             QWidget* parent)
    : QDialog(parent, Qt::Window), fetch_(std::move(fetch)), items_(std::move(items)),
      index_(qBound(0, index, int(items_.size()) - 1)) {
  setObjectName("libraryViewer");
  setAttribute(Qt::WA_DeleteOnClose);
  setMinimumSize(400, 300);
  auto* row = new QHBoxLayout(this);
  previous_ = button(QStringLiteral("◀"), "libraryViewerPrevious", this);
  next_ = button(QStringLiteral("▶"), "libraryViewerNext", this);
  previous_->setAccessibleName(tr("Previous image"));
  next_->setAccessibleName(tr("Next image"));
  scroll_ = new QScrollArea(this);
  scroll_->setWidgetResizable(true);
  scroll_->setFrameShape(QFrame::NoFrame);
  scroll_->setFocusPolicy(Qt::NoFocus);
  canvas_ = plain_label(scroll_);
  canvas_->setObjectName("libraryViewerImage");
  canvas_->setAlignment(Qt::AlignCenter);
  scroll_->setWidget(canvas_);
  scroll_->viewport()->installEventFilter(this);
  row->addWidget(previous_, 0, Qt::AlignVCenter);
  row->addWidget(scroll_, 1);
  row->addWidget(next_, 0, Qt::AlignVCenter);
  for (auto* nav : {previous_, next_}) {
    nav->setFocusPolicy(Qt::NoFocus);
    nav->setAutoDefault(false);
    nav->setVisible(items_.size() > 1);
  }
  connect(previous_, &QPushButton::clicked, this, [this] { step(-1); });
  connect(next_, &QPushButton::clicked, this, [this] { step(1); });

  auto on = [this](const QKeySequence& key, auto action) {
    connect(new QShortcut(key, this), &QShortcut::activated, this, action);
  };
  on(Qt::Key_Left, [this] { step(-1); });
  on(Qt::Key_Right, [this] { step(1); });
  on(Qt::CTRL | Qt::Key_W, [this] { close(); });
  on(Qt::Key_F11, [this] { isFullScreen() ? showMaximized() : showFullScreen(); });
  on(Qt::Key_Plus, [this] { zoom_by(kZoomStep); });
  on(Qt::Key_Equal, [this] { zoom_by(kZoomStep); });
  on(Qt::Key_Minus, [this] { zoom_by(-kZoomStep); });
  on(Qt::Key_0, [this] { fit(Fit::Window); });
  on(Qt::Key_1, [this] { fit(Fit::None); });
  on(Qt::Key_W, [this] { fit(Fit::Width); });
  on(Qt::Key_H, [this] { fit(Fit::Height); });
  on(Qt::Key_R, [this] { rotate(90); });
  on(Qt::Key_L, [this] { rotate(-90); });
  on(QKeySequence::Copy, [this] {
    if (!image_.isNull()) QApplication::clipboard()->setImage(image_);
  });
  setToolTip(tr("← → browse · Ctrl+wheel or +/− zoom · 0 fit · W width · H height · 1 actual size\n"
                "R/L rotate · F11 fullscreen · Ctrl+C copy · Esc close"));
  load();
  showMaximized();
}

void LibraryViewer::load() {
  const auto serial = ++request_;
  decode_job_.cancel();
  scale_job_.cancel();
  image_ = {};
  rotation_ = 0;
  fit_ = Fit::Window;
  canvas_->setText(tr("Loading…"));
  if (items_.isEmpty()) return;
  render();
  const auto& item = items_.at(index_);
  if (!item.data.isEmpty()) return show_bytes(item.data);
  fetch_("preview", {{"ref_id", item.id}},
         [viewer = QPointer<LibraryViewer>(this), serial](const ApiResponse& response) {
    if (viewer && viewer->request_ == serial)
      viewer->show_bytes(response.ok ? response.raw_body : QByteArray{});
  });
}

void LibraryViewer::show_bytes(const QByteArray& bytes) {
  decode_job_.start([bytes](const auto&) { return full_image(bytes); }, [this](const QImage& image) {
    image_ = image;
    if (image_.isNull()) canvas_->setText(tr("Preview unavailable"));
    render();
  });
}

void LibraryViewer::render() {
  if (items_.isEmpty()) return;
  QString title = items_.at(index_).label;
  if (!image_.isNull()) {
    const auto shown = rotation_ % 180 ? image_.size().transposed() : image_.size();
    const auto room = scroll_->viewport()->size();
    const double across = double(room.width()) / shown.width();
    const double down = double(room.height()) / shown.height();
    if (fit_ == Fit::Window) zoom_ = std::min({across, down, 1.0});
    else if (fit_ == Fit::Width) zoom_ = across;
    else if (fit_ == Fit::Height) zoom_ = down;
    const auto size = (shown * zoom_).expandedTo({1, 1});
    // The last picture stays up until the new one is ready; only the newest size is kept.
    scale_job_.start(
        [image = image_, rotation = rotation_, size](const auto&) { return scaled_image(image, rotation, size); },
        [this](QImage scaled) { canvas_->setPixmap(QPixmap::fromImage(std::move(scaled))); });
    title += QStringLiteral(" [%1%]").arg(qRound(zoom_ * 100));
  }
  if (items_.size() > 1) title += QStringLiteral(" (%1/%2)").arg(index_ + 1).arg(items_.size());
  setWindowTitle(title);
}

void LibraryViewer::step(int by) {
  if (items_.size() < 2) return;
  index_ = (index_ + by + int(items_.size())) % int(items_.size());
  load();
}

void LibraryViewer::zoom_by(double delta) {
  if (image_.isNull()) return;
  fit_ = Fit::None;
  zoom_ = qBound(0.1, zoom_ + delta, 5.0);
  render();
}

void LibraryViewer::fit(Fit mode) {
  fit_ = mode;
  if (mode == Fit::None) zoom_ = 1.0;
  render();
}

void LibraryViewer::rotate(int degrees) {
  rotation_ = (rotation_ + degrees + 360) % 360;
  render();
}

bool LibraryViewer::eventFilter(QObject* watched, QEvent* event) {
  if (watched == scroll_->viewport()) {
    if (event->type() == QEvent::Resize && fit_ != Fit::None) render();
    if (event->type() == QEvent::Wheel) {
      auto* wheel = static_cast<QWheelEvent*>(event);
      if (wheel->modifiers().testFlag(Qt::ControlModifier) && wheel->angleDelta().y()) {
        zoom_by(wheel->angleDelta().y() > 0 ? kZoomStep : -kZoomStep);
        return true;
      }
    }
  }
  return QDialog::eventFilter(watched, event);
}

}  // namespace rp::dashboard::private_catalog
