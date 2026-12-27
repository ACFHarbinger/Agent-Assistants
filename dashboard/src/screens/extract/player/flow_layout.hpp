#pragma once

#include <QLayout>

#include <vector>

namespace rp::dashboard::extract {

// Left-to-right layout that wraps onto a new line when the row runs out of width.
// Lets the Extract player keep every transport and range control in one row on a
// wide window without forcing a large minimum width on a narrow one.
// add_stretch_marker() starts a group that is pushed to the right edge of its line,
// like QBoxLayout::addStretch; when the group does not fit, it moves to its own line.
class FlowLayout final : public QLayout {
 public:
  explicit FlowLayout(QWidget* parent = nullptr, int h_spacing = 6, int v_spacing = 4);
  ~FlowLayout() override;

  // Items after the marker on the same line are right-aligned.
  void add_stretch_marker();

  // The gaps between items and between lines; ui::theme_flow_gaps() keeps them the theme's.
  void set_gaps(int across, int down);
  int gap_across() const { return h_space_; }
  int gap_down() const { return v_space_; }

  void addItem(QLayoutItem* item) override;
  Qt::Orientations expandingDirections() const override { return {}; }
  bool hasHeightForWidth() const override { return true; }
  int heightForWidth(int width) const override;
  int count() const override { return static_cast<int>(items_.size()); }
  QLayoutItem* itemAt(int index) const override;
  QLayoutItem* takeAt(int index) override;
  QSize minimumSize() const override;
  QSize sizeHint() const override;
  void setGeometry(const QRect& rect) override;

 private:
  int do_layout(const QRect& rect, bool test_only) const;

  std::vector<QLayoutItem*> items_;
  std::vector<bool> stretch_before_;
  bool pending_stretch_ = false;
  int h_space_;
  int v_space_;
};

}  // namespace rp::dashboard::extract
