#include "flow_layout.hpp"

#include <QWidget>

#include <algorithm>

namespace rp::dashboard::extract {

FlowLayout::FlowLayout(QWidget* parent, int h_spacing, int v_spacing)
    : QLayout(parent), h_space_(h_spacing), v_space_(v_spacing) {
  setContentsMargins(0, 0, 0, 0);
}

FlowLayout::~FlowLayout() {
  for (QLayoutItem* item : items_) delete item;
  items_.clear();
}

void FlowLayout::set_gaps(int across, int down) {
  if (across == h_space_ && down == v_space_) return;
  h_space_ = across;
  v_space_ = down;
  invalidate();
}

void FlowLayout::add_stretch_marker() { pending_stretch_ = true; }

void FlowLayout::addItem(QLayoutItem* item) {
  items_.push_back(item);
  stretch_before_.push_back(pending_stretch_);
  pending_stretch_ = false;
}

int FlowLayout::heightForWidth(int width) const { return do_layout(QRect(0, 0, width, 0), true); }

QLayoutItem* FlowLayout::itemAt(int index) const {
  if (index < 0 || index >= count()) return nullptr;
  return items_[static_cast<size_t>(index)];
}

QLayoutItem* FlowLayout::takeAt(int index) {
  if (index < 0 || index >= count()) return nullptr;
  QLayoutItem* item = items_[static_cast<size_t>(index)];
  items_.erase(items_.begin() + index);
  stretch_before_.erase(stretch_before_.begin() + index);
  return item;
}

QSize FlowLayout::minimumSize() const {
  QSize size;
  for (const QLayoutItem* item : items_) {
    if (!item->isEmpty()) size = size.expandedTo(item->minimumSize());
  }
  const QMargins m = contentsMargins();
  return size + QSize(m.left() + m.right(), m.top() + m.bottom());
}

QSize FlowLayout::sizeHint() const {
  // Prefer a single line: the sum of the item widths.
  int w = 0;
  int h = 0;
  for (const QLayoutItem* item : items_) {
    if (item->isEmpty()) continue;
    const QSize hint = item->sizeHint();
    w += hint.width() + (w > 0 ? h_space_ : 0);
    h = std::max(h, hint.height());
  }
  const QMargins m = contentsMargins();
  return {w + m.left() + m.right(), h + m.top() + m.bottom()};
}

void FlowLayout::setGeometry(const QRect& rect) {
  QLayout::setGeometry(rect);
  do_layout(rect, false);
}

int FlowLayout::do_layout(const QRect& rect, bool test_only) const {
  const QMargins m = contentsMargins();
  const QRect area = rect.adjusted(m.left(), m.top(), -m.right(), -m.bottom());
  const int avail = std::max(1, area.width());

  // Split the visible items into lines, then place each line.
  struct Line {
    std::vector<size_t> items;
    int width = 0;
    int height = 0;
  };
  // An item wider than the row gets the whole row, not more.
  const auto size_in_row = [this, avail](size_t i) {
    const QSize hint = items_[i]->sizeHint();
    return QSize(std::min(hint.width(), avail), hint.height());
  };
  // Width of the group that starts at a stretch marker and runs to the next marker.
  const auto group_width = [&](size_t first) {
    int w = 0;
    for (size_t j = first; j < items_.size(); ++j) {
      if (j > first && stretch_before_[j]) break;
      if (items_[j]->isEmpty()) continue;
      w += size_in_row(j).width() + (w > 0 ? h_space_ : 0);
    }
    return w;
  };
  std::vector<Line> lines(1);
  for (size_t i = 0; i < items_.size(); ++i) {
    if (items_[i]->isEmpty()) continue;
    const QSize hint = size_in_row(i);
    Line& cur = lines.back();
    const int needed = cur.items.empty() ? hint.width() : cur.width + h_space_ + hint.width();
    // A group after a stretch marker moves to a new line whole rather than splitting.
    const bool group_wraps = stretch_before_[i] && !cur.items.empty() &&
                             cur.width + h_space_ + group_width(i) > avail;
    if (!cur.items.empty() && (needed > avail || group_wraps)) {
      lines.push_back(Line{});
      lines.back().items.push_back(i);
      lines.back().width = hint.width();
      lines.back().height = hint.height();
      continue;
    }
    cur.items.push_back(i);
    cur.width = needed;
    cur.height = std::max(cur.height, hint.height());
  }

  int y = area.y();
  for (const Line& line : lines) {
    if (line.items.empty()) continue;
    if (!test_only) {
      int x = area.x();
      const int slack = std::max(0, avail - line.width);
      bool shifted = false;
      for (size_t k = 0; k < line.items.size(); ++k) {
        const size_t i = line.items[k];
        if (!shifted && stretch_before_[i]) {  // Right-align the rest of the line.
          x += slack;
          shifted = true;
        }
        const QSize hint = size_in_row(i);
        const int dy = (line.height - hint.height()) / 2;
        items_[i]->setGeometry(QRect(QPoint(x, y + dy), hint));
        x += hint.width() + h_space_;
      }
    }
    y += line.height + v_space_;
  }
  return std::max(0, y - v_space_ - rect.y() + m.bottom());
}

}  // namespace rp::dashboard::extract
