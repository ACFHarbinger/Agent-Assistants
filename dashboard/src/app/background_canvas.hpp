#pragma once

// The main window's central widget. With a background image on it paints the image (fill,
// fit, stretch, tile or center) at the chosen opacity over the window colour, then a dim veil
// of the window colour so text stays readable; the theme makes the containers above it
// transparent. The image is read from its path and never copied. When it is off, or the file
// cannot be read, it paints the plain window colour.

#include <QColor>
#include <QImage>
#include <QPixmap>
#include <QString>
#include <QWidget>

#include "core/theme.hpp"

namespace rp::dashboard {

class BackgroundCanvas : public QWidget {
  Q_OBJECT

 public:
  explicit BackgroundCanvas(QWidget* parent = nullptr);

  // Shows `layer` when `enabled` and its path is set. Returns whether an image is now shown;
  // false with error() set when the file is missing or not an image.
  bool set_background(bool enabled, const BackgroundLayer& layer, const QColor& window_bg);

  bool image_active() const { return active_; }
  QString error() const { return error_; }
  QString image_path() const { return path_; }

  // Largest side the decoder keeps; bigger images are read scaled down.
  static constexpr int kMaxImageSide = 8192;

 protected:
  void paintEvent(QPaintEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;

 private:
  bool load(const QString& path);
  const QPixmap& scaled_for_size();

  QColor window_bg_{QStringLiteral("#131116")};
  BackgroundLayer layer_;
  bool active_ = false;
  QString path_;
  QString error_;
  QImage image_;
  QPixmap scaled_;
  QSize scaled_size_;
  BackgroundFit scaled_fit_ = BackgroundFit::Fill;
  qreal scaled_dpr_ = 0;
};

}  // namespace rp::dashboard
