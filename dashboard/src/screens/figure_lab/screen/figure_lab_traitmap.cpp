#include "screens/figure_lab/screen/figure_lab_traitmap.hpp"

#include <QEvent>
#include <QHelpEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QToolTip>

#include <algorithm>
#include <array>
#include <cmath>

namespace rp::dashboard::figure_lab {
namespace {

// The reference sequential ramp (blue, steps 100..700), light to dark.
constexpr std::array<QRgb, 13> kRamp{0xcce3fd, 0xb6d5f8, 0x9dc8f7, 0x84b9f3, 0x6aabf1,
                                     0x519ced, 0x338ced, 0x257de0, 0x2370cd, 0x1b64be,
                                     0x1757ac, 0x0f4a96, 0x0e3d7e};

constexpr int kLeftLabels = 110;  // y value labels
constexpr int kTopLabels = 22;    // x field name
constexpr int kBottomLabels = 40; // x value labels and the legend
constexpr int kGap = 2;           // surface gap between cells

}  // namespace

TraitMapGrid::TraitMapGrid(QWidget* parent) : QWidget(parent) {
  setMouseTracking(true);
  setObjectName(QStringLiteral("figureLabTraitGrid"));
}

void TraitMapGrid::setMap(const TraitMap& map) {
  map_ = map;
  hover_.reset();
  update();
}

QColor TraitMapGrid::countColor(int count, int max_count) {
  if (count <= 0) return {};
  if (max_count <= 1) return QColor(kRamp[6]);
  const double t = std::clamp(static_cast<double>(count - 1) / (max_count - 1), 0.0, 1.0);
  const auto i = static_cast<std::size_t>(std::lround(t * (kRamp.size() - 1)));
  return QColor(kRamp[i]);
}

QRect TraitMapGrid::plotRect() const {
  return rect().adjusted(kLeftLabels, kTopLabels, -8, -kBottomLabels);
}

QRect TraitMapGrid::cellRect(int column, int row) const {
  const QRect plot = plotRect();
  const int cols = std::max<int>(1, static_cast<int>(map_.xs.size()));
  const int rows = std::max<int>(1, static_cast<int>(map_.ys.size()));
  const double cw = static_cast<double>(plot.width()) / cols;
  const double ch = static_cast<double>(plot.height()) / rows;
  const int x0 = plot.left() + static_cast<int>(std::lround(column * cw));
  const int x1 = plot.left() + static_cast<int>(std::lround((column + 1) * cw));
  const int y0 = plot.top() + static_cast<int>(std::lround(row * ch));
  const int y1 = plot.top() + static_cast<int>(std::lround((row + 1) * ch));
  return QRect(QPoint(x0, y0), QPoint(x1 - kGap, y1 - kGap));
}

std::optional<QPair<int, int>> TraitMapGrid::cellAt(const QPoint& pos) const {
  if (!hasMap()) return std::nullopt;
  for (int c = 0; c < map_.xs.size(); ++c) {
    for (int r = 0; r < map_.ys.size(); ++r) {
      if (cellRect(c, r).adjusted(0, 0, kGap, kGap).contains(pos)) return QPair<int, int>{c, r};
    }
  }
  return std::nullopt;
}

QStringList TraitMapGrid::idsAt(int column, int row) const {
  if (column < 0 || row < 0 || column >= map_.xs.size() || row >= map_.ys.size()) return {};
  const TraitCell* cell = map_.cell(map_.xs[column], map_.ys[row]);
  return cell ? cell->ids : QStringList();
}

QString TraitMapGrid::tooltipAt(int column, int row) const {
  if (column < 0 || row < 0 || column >= map_.xs.size() || row >= map_.ys.size()) return {};
  const QString& x = map_.xs[column];
  const QString& y = map_.ys[row];
  QString out = QStringLiteral("%1 = %2, %3 = %4\n").arg(map_.x_field, x, map_.y_field, y);
  const TraitCell* cell = map_.cell(x, y);
  if (!cell) return out + QStringLiteral("Empty: no character card has this pair.");
  out += QStringLiteral("%1 character(s): %2").arg(cell->count).arg(cell->ids.join(QStringLiteral(", ")));
  if (!cell->split.isEmpty()) {
    QStringList parts;
    for (const auto& [value, n] : cell->split) parts << QStringLiteral("%1 %2").arg(value).arg(n);
    out += QStringLiteral("\n%1: %2").arg(map_.split_field, parts.join(QStringLiteral(", ")));
  }
  return out + QStringLiteral("\nClick to select them in the subject list.");
}

bool TraitMapGrid::event(QEvent* event) {
  if (event->type() == QEvent::ToolTip) {
    auto* help = static_cast<QHelpEvent*>(event);
    if (const auto at = cellAt(help->pos())) {
      QToolTip::showText(help->globalPos(), tooltipAt(at->first, at->second), this,
                         cellRect(at->first, at->second));
    } else {
      QToolTip::hideText();
      event->ignore();
    }
    return true;
  }
  return QWidget::event(event);
}

void TraitMapGrid::mouseMoveEvent(QMouseEvent* event) {
  const auto at = cellAt(event->position().toPoint());
  if (at != hover_) {
    hover_ = at;
    update();
  }
  QWidget::mouseMoveEvent(event);
}

void TraitMapGrid::mouseReleaseEvent(QMouseEvent* event) {
  if (event->button() == Qt::LeftButton) {
    if (const auto at = cellAt(event->position().toPoint())) {
      emit cellClicked(idsAt(at->first, at->second), map_.xs[at->first], map_.ys[at->second]);
    }
  }
  QWidget::mouseReleaseEvent(event);
}

void TraitMapGrid::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);
  const QPalette pal = palette();
  p.fillRect(rect(), pal.window());
  const QColor ink = pal.color(QPalette::WindowText);
  QColor muted = ink;
  muted.setAlphaF(0.6f);
  if (!hasMap()) {
    p.setPen(muted);
    p.drawText(rect(), Qt::AlignCenter, QStringLiteral("No trait map loaded."));
    return;
  }
  const int max_count = map_.max_count();
  QFont small = font();
  small.setPointSizeF(std::max(7.0, small.pointSizeF() - 1));

  // Field names: y on the left above its values, x above the grid.
  p.setPen(ink);
  p.setFont(small);
  p.drawText(QRect(0, 0, kLeftLabels - 6, kTopLabels), Qt::AlignRight | Qt::AlignVCenter,
             map_.y_field + QStringLiteral(" ↓"));
  p.drawText(QRect(kLeftLabels, 0, width() - kLeftLabels, kTopLabels), Qt::AlignLeft | Qt::AlignVCenter,
             map_.x_field + QStringLiteral(" →"));

  for (int r = 0; r < map_.ys.size(); ++r) {
    const QRect row = cellRect(0, r);
    p.setPen(ink);
    p.drawText(QRect(0, row.top(), kLeftLabels - 8, row.height()), Qt::AlignRight | Qt::AlignVCenter,
               map_.ys[r]);
  }
  for (int c = 0; c < map_.xs.size(); ++c) {
    const QRect col = cellRect(c, static_cast<int>(map_.ys.size()) - 1);
    p.setPen(ink);
    p.drawText(QRect(col.left(), col.bottom() + 4, col.width(), 16), Qt::AlignHCenter | Qt::AlignTop,
               map_.xs[c]);
  }

  QFont bold = font();
  bold.setBold(true);
  for (int c = 0; c < map_.xs.size(); ++c) {
    for (int r = 0; r < map_.ys.size(); ++r) {
      const QRectF cell = cellRect(c, r);
      const TraitCell* data = map_.cell(map_.xs[c], map_.ys[r]);
      if (data) {
        const QColor fill = countColor(data->count, max_count);
        p.setPen(Qt::NoPen);
        p.setBrush(fill);
        p.drawRoundedRect(cell, 4, 4);
        // Text ink on light steps, white on dark ones.
        p.setPen(fill.lightnessF() > 0.62 ? QColor(0x1b, 0x1b, 0x1b) : QColor(Qt::white));
        p.setFont(bold);
        p.drawText(cell, Qt::AlignCenter, QString::number(data->count));
      } else {
        // Empty: hatched, dashed outline, no number that could read as a count.
        QColor hatch = ink;
        hatch.setAlphaF(0.28f);
        p.setBrush(QBrush(hatch, Qt::BDiagPattern));
        QPen outline(muted, 1.2, Qt::DashLine);
        p.setPen(outline);
        p.drawRoundedRect(cell.adjusted(0.6, 0.6, -0.6, -0.6), 4, 4);
        p.setFont(small);
        p.setPen(muted);
        p.drawText(cell, Qt::AlignCenter, QStringLiteral("empty"));
      }
      if (hover_ && hover_->first == c && hover_->second == r) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(pal.color(QPalette::Highlight), 2));
        p.drawRoundedRect(cell.adjusted(1, 1, -1, -1), 4, 4);
      }
    }
  }

  // Legend: the ramp from 1 to the maximum, and the empty swatch.
  const int ly = height() - 16;
  int lx = kLeftLabels;
  p.setFont(small);
  p.setPen(ink);
  p.drawText(QRect(lx, ly - 2, 60, 16), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("count 1"));
  lx += 56;
  const int steps = std::max(1, std::min(max_count, 8));
  for (int i = 0; i < steps; ++i) {
    const int count = steps == 1 ? 1 : 1 + static_cast<int>(std::lround(i * (max_count - 1.0) / (steps - 1)));
    p.setPen(Qt::NoPen);
    p.setBrush(countColor(count, max_count));
    p.drawRect(QRectF(lx + i * 16, ly, 14, 10));
  }
  lx += steps * 16 + 6;
  p.setPen(ink);
  p.drawText(QRect(lx, ly - 2, 60, 16), Qt::AlignLeft | Qt::AlignVCenter, QString::number(max_count));
  lx += 40;
  QColor hatch = ink;
  hatch.setAlphaF(0.28f);
  p.setBrush(QBrush(hatch, Qt::BDiagPattern));
  p.setPen(QPen(muted, 1, Qt::DashLine));
  p.drawRect(QRectF(lx, ly, 14, 10));
  p.setPen(ink);
  p.drawText(QRect(lx + 18, ly - 2, 140, 16), Qt::AlignLeft | Qt::AlignVCenter,
             QStringLiteral("empty (no card)"));
}

}  // namespace rp::dashboard::figure_lab
