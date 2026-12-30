#pragma once

#include "stitch_repair_model.hpp"

#include <QImage>
#include <QWidget>

class QTimer;

namespace rp::dashboard::stitch_repair {

class StitchRepairCanvas : public QWidget {
  Q_OBJECT

 public:
  enum class Mode { Original, Repair, Swipe, Blink, Difference, Residual };
  enum class Tool { Seam, Mask, Erase };

  explicit StitchRepairCanvas(QWidget* parent = nullptr);

  void set_pair(const QImage& original, const QImage& repair);
  void set_mode(Mode mode);
  void set_tool(Tool tool);
  void set_brush_radius(int radius);
  void set_swipe(int x);
  void set_doc(const RepairDoc& doc);
  const RepairDoc& doc() const { return doc_; }
  RepairDoc& doc() { return doc_; }

  void place_seam_point(int x, int y);
  void paint_mask_at(int x, int y);
  QImage loupe_image(int x, int y, int radius = 24) const;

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
  void apply_stroke(const QPoint& image_pt);

  QImage original_;
  QImage repair_;
  RepairDoc doc_;
  Mode mode_ = Mode::Swipe;
  Tool tool_ = Tool::Seam;
  int brush_radius_ = 2;
  int swipe_x_ = 0;
  bool blink_repair_ = false;
  bool drawing_ = false;
  QTimer* blink_timer_ = nullptr;
};

}  // namespace rp::dashboard::stitch_repair
