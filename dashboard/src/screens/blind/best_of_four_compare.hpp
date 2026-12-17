#pragma once

#include <QImage>
#include <QLabel>
#include <QPoint>
#include <QPointF>
#include <QSlider>
#include <QTimer>
#include <QWidget>

#include <array>
#include <optional>

#include "screens/inspect/inspect_model.hpp"

namespace rp::dashboard::blind {

// Two of a sheet's candidates at their native size, in one of the Inspect screen's modes (side by side,
// swipe, blink or difference), under one zoom and pan, with a loupe on the native pixels under the pointer.
// It only displays: picking stays with BestOfFourWidget.
class FourCompare : public QWidget {
  Q_OBJECT

 public:
  static constexpr int kLoupeSpan = 48;  // native pixels across the loupe
  static constexpr int kLoupeScale = 4;
  static constexpr double kDiffGain = 4.0;

  explicit FourCompare(QWidget* parent = nullptr);

  void clear();
  void set_image(int slot, const QImage& image);  // slot 1..4, unscaled
  void set_mode(inspect::Mode mode);
  inspect::Mode mode() const { return mode_; }
  void set_pair(int slot_a, int slot_b);

  void set_blink_shows_b(bool show_b);
  bool blink_running() const { return blink_timer_.isActive(); }
  void set_swipe_ratio(double ratio);
  // What the mode draws, at A's native size. Side by side draws A and B in two panes; this is then A.
  const QImage& picture() const { return picture_; }

  // One view for both candidates, in the coordinates of a single pane.
  inspect::View view() const { return view_; }
  void zoom_view(double factor, QPointF at);
  void pan_view(QPointF delta);
  void fit();
  void actual_size();

  // The loupe point is a pixel of A. B is read at the same relative position.
  void set_loupe(std::optional<QPoint> pixel);
  // kLoupeSpan native pixels square around the loupe point, from A (side 0) or B (side 1); null without one.
  QImage loupe(int side) const;

 protected:
  void showEvent(QShowEvent* event) override;
  void hideEvent(QHideEvent* event) override;

 private:
  class Canvas;

  const QImage& image_a() const { return images_[slot_a_ - 1]; }
  const QImage& image_b() const { return images_[slot_b_ - 1]; }
  QSize pane_size() const;
  void refresh();
  void sync_blink();
  void show_loupe();
  void paint_canvas(QPainter& painter, const QSize& size) const;

  std::array<QImage, 4> images_;
  int slot_a_ = 1;
  int slot_b_ = 2;
  inspect::Mode mode_ = inspect::Mode::Side;
  bool blink_shows_b_ = false;
  double swipe_ratio_ = 0.5;
  QImage picture_;
  inspect::View view_{};
  bool user_view_ = false;
  std::optional<QPoint> loupe_point_;
  QTimer blink_timer_;
  Canvas* canvas_ = nullptr;
  QSlider* swipe_slider_ = nullptr;
  QWidget* swipe_row_ = nullptr;
  std::array<QLabel*, 2> loupe_labels_ = {nullptr, nullptr};
  std::array<QLabel*, 2> loupe_captions_ = {nullptr, nullptr};
};

}  // namespace rp::dashboard::blind
