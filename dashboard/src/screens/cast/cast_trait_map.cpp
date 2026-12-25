#include "screens/cast/cast_trait_map.hpp"

#include <QMouseEvent>
#include <QPainter>
#include <QPair>
#include <QToolTip>

#include <algorithm>

#include "screens/cast/cast_model.hpp"
#include "screens/cast/cast_theme.hpp"

namespace rp::dashboard::cast {

TraitMapGrid::TraitMapGrid(QWidget* parent) : QWidget(parent) {
  setMouseTracking(true);
  setAccessibleName(QStringLiteral("Trait map"));
}

void TraitMapGrid::set_map(const TraitMap& map) {
  map_ = map;
  update();
}

void TraitMapGrid::set_overlay(const LibraryView& library, int dial) {
  library_ = library;
  dial_ = dial;
  update();
}

void TraitMapGrid::set_selected(const QString& id) {
  selected_ = id;
  update();
}

QRect TraitMapGrid::plot_rect() const {
  return rect().adjusted(72, 8, -8, -28);
}

QRect TraitMapGrid::cell_rect(int column, int row) const {
  const QRect plot = plot_rect();
  const int cols = std::max(1, static_cast<int>(map_.xs.size()));
  const int rows = std::max(1, static_cast<int>(map_.ys.size()));
  const int w = plot.width() / cols;
  const int h = plot.height() / rows;
  return {plot.left() + column * w, plot.top() + row * h, w - 2, h - 2};
}

std::optional<QPair<int, int>> TraitMapGrid::cell_at(const QPoint& pos) const {
  for (int row = 0; row < map_.ys.size(); ++row) {
    for (int column = 0; column < map_.xs.size(); ++column) {
      if (cell_rect(column, row).contains(pos)) return QPair<int, int>{column, row};
    }
  }
  return std::nullopt;
}

void TraitMapGrid::paintEvent(QPaintEvent*) {
  QPainter painter(this);
  const Colors colors = theme_colors(this);
  painter.fillRect(rect(), colors.surface);
  if (map_.xs.isEmpty() || map_.ys.isEmpty()) {
    painter.setPen(colors.muted);
    painter.drawText(rect(), Qt::AlignCenter, QStringLiteral("No trait map in this reply"));
    return;
  }
  int max_count = 1;
  for (const TraitCell& cell : map_.cells) max_count = std::max(max_count, cell.count);

  painter.setPen(colors.muted);
  for (int row = 0; row < map_.ys.size(); ++row) {
    const QRect cell = cell_rect(0, row);
    painter.drawText(QRect(4, cell.top(), 66, cell.height()), Qt::AlignVCenter | Qt::AlignRight,
                     map_.ys.at(row));
  }
  for (int column = 0; column < map_.xs.size(); ++column) {
    const QRect cell = cell_rect(column, map_.ys.size() - 1);
    painter.drawText(QRect(cell.left(), plot_rect().bottom() + 4, cell.width(), 20),
                     Qt::AlignHCenter | Qt::AlignTop, map_.xs.at(column));
  }

  for (int row = 0; row < map_.ys.size(); ++row) {
    for (int column = 0; column < map_.xs.size(); ++column) {
      const QString x = map_.xs.at(column);
      const QString y = map_.ys.at(row);
      const QRect cell = cell_rect(column, row);
      const TraitCell* held = map_.cell(x, y);
      const TraitRing* ring = map_.ring(x, y);
      const LibraryCell* overlay = library_.cell(x, y);
      const bool overlay_on = !library_.cells.empty();
      const CellEmphasis light = cell_emphasis(overlay_on, overlay, dial_);
      if (held) {
        const double t = static_cast<double>(held->count) / max_count;
        QColor fill = ramp_color(colors, 0.25 + 0.75 * t);
        if (light == CellEmphasis::ExploitLit) fill = colors.accent;
        if (light == CellEmphasis::ExploreDim) fill = colors.raised;
        painter.fillRect(cell, fill);
        painter.setPen(colors.text);
        QString label = QString::number(held->count);
        if (overlay) {
          label += QStringLiteral("\nR%1 A%2")
                       .arg(overlay->references)
                       .arg(overlay->archived);
        }
        painter.drawText(cell, Qt::AlignCenter, label);
        bool chosen = false;
        for (const QString& id : held->ids) {
          if (matches_selection(selected_, id)) chosen = true;
        }
        if (chosen) {
          painter.setPen(QPen(colors.accent, 2));
          painter.setBrush(Qt::NoBrush);
          painter.drawRect(cell.adjusted(1, 1, -1, -1));
        }
      } else {
        QColor fill = colors.raised;
        if (light == CellEmphasis::ExploreLit) fill = colors.warn;
        painter.fillRect(cell, fill);
        painter.setPen(QPen(colors.border, 1, Qt::DashLine));
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(cell);
        if (overlay && (overlay->references || overlay->archived || overlay->concepts)) {
          painter.setPen(colors.text);
          painter.drawText(cell, Qt::AlignCenter,
                           QStringLiteral("R%1 A%2 C%3")
                               .arg(overlay->references)
                               .arg(overlay->archived)
                               .arg(overlay->concepts));
        }
        if (ring) {
          painter.setPen(QPen(colors.warn, 2));
          const int side = std::min(cell.width(), cell.height()) / 2;
          painter.drawEllipse(cell.center(), side / 2, side / 2);
        }
      }
    }
  }
}

void TraitMapGrid::mouseMoveEvent(QMouseEvent* event) {
  hover_ = cell_at(event->pos());
  if (!hover_) {
    QToolTip::hideText();
    return;
  }
  const QString x = map_.xs.at(hover_->first);
  const QString y = map_.ys.at(hover_->second);
  QString tip = x + QStringLiteral(" × ") + y;
  if (const TraitCell* held = map_.cell(x, y)) {
    tip += QStringLiteral("\n%1 character(s)").arg(held->count);
  } else if (const TraitRing* ring = map_.ring(x, y)) {
    tip += QStringLiteral("\nEmpty. %1 partial card(s) could land here.\nSettling: %2")
               .arg(ring->possible_count)
               .arg(ring->settle.join(QStringLiteral(", ")));
  } else {
    tip += QStringLiteral("\nEmpty");
  }
  if (const LibraryCell* overlay = library_.cell(x, y)) {
    tip += QStringLiteral("\nReference %1, Archived %2, Concept %3")
               .arg(overlay->references)
               .arg(overlay->archived)
               .arg(overlay->concepts);
  } else if (library_.cells.empty()) {
    tip += QStringLiteral("\nNo catalog overlay; card counts only.");
  }
  QToolTip::showText(event->globalPosition().toPoint(), tip, this);
}

void TraitMapGrid::mouseReleaseEvent(QMouseEvent* event) {
  const auto hit = cell_at(event->pos());
  if (!hit) return;
  const QString x = map_.xs.at(hit->first);
  const QString y = map_.ys.at(hit->second);
  if (const TraitCell* held = map_.cell(x, y)) {
    emit cell_picked(held->ids, x, y);
    return;
  }
  if (const TraitRing* ring = map_.ring(x, y)) {
    QStringList ids;
    for (const TraitPossible& row : ring->possible) ids << row.id;
    emit ring_picked(ids, x, y, ring->settle);
  }
}

}  // namespace rp::dashboard::cast
