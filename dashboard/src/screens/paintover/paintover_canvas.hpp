#pragma once

#include "paintover_model.hpp"

#include <QColor>
#include <QImage>
#include <QWidget>

namespace rp::dashboard::paintover {

class PaintoverCanvas : public QWidget {
  Q_OBJECT

 public:
  explicit PaintoverCanvas(QWidget* parent = nullptr);

  void set_still(const QImage& still);
  void set_doc(const PaintDoc& doc);
  const PaintDoc& doc() const { return doc_; }
  PaintDoc& doc() { return doc_; }

  void set_layer_index(int index);
  int layer_index() const { return layer_index_; }
  void set_brush_radius(int radius);
  void set_brush_color(const QColor& color);
  void set_erase(bool erase);

  void paint_at(int x, int y);
  void begin_stroke_at(int x, int y);

 signals:
  void edited();
  void hover_pixel(int x, int y);

 protected:
  void paintEvent(QPaintEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;

 private:
  QPoint image_pos(const QPoint& widget_pos) const;
  QImage composed() const;
  QColor parse_color(const std::string& color) const;

  QImage still_;
  PaintDoc doc_;
  int layer_index_ = 0;
  int brush_radius_ = 1;
  QColor brush_color_ = QColor(192, 64, 64);
  bool erase_ = false;
  bool drawing_ = false;
};

}  // namespace rp::dashboard::paintover
