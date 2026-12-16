#include "ui/charts/hub_charts.hpp"

#include <QEvent>
#include <QFont>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPen>
#include <QToolTip>

#include <algorithm>
#include <cmath>

#include "ui/charts/hub_charts_detail.hpp"

namespace rp::dashboard::ui {

using namespace detail_hub_charts;

// ============================================================================ DotMatrixHeatmapWidget

DotMatrixHeatmapWidget::DotMatrixHeatmapWidget(QWidget* parent) : QWidget(parent) {
  setMouseTracking(true);
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
  setMinimumHeight(180);
}

void DotMatrixHeatmapWidget::set_rows(const std::vector<HeatmapRow>& rows) {
  rows_ = rows;
  if (hovered_.row >= static_cast<int>(rows_.size())) {
    hovered_ = {};
  }
  update();
}

void DotMatrixHeatmapWidget::set_window_label(const QString& window) {
  window_label_ = window.isEmpty() ? QStringLiteral("24h") : window;
  update();
}

void DotMatrixHeatmapWidget::set_selected_agent(const QString& agent_id) {
  selected_agent_ = agent_id;
  update();
}

void DotMatrixHeatmapWidget::set_accent_color(const QColor& color) {
  accent_override_ = color;
  update();
}

QSize DotMatrixHeatmapWidget::sizeHint() const { return {460, 210}; }
QSize DotMatrixHeatmapWidget::minimumSizeHint() const { return {280, 160}; }

QRectF DotMatrixHeatmapWidget::grid_rect() const {
  return QRectF(rect()).adjusted(96.0, 50.0, -14.0, -14.0);
}

DotMatrixHeatmapWidget::HitCell DotMatrixHeatmapWidget::hit_test(const QPoint& pos) const {
  if (rows_.empty()) return {};
  const QRectF g = grid_rect();
  if (pos.y() < g.top() || pos.y() > g.bottom()) return {};
  const qreal row_h = g.height() / static_cast<qreal>(rows_.size());
  if (row_h <= 0.0) return {};
  const int row = static_cast<int>((pos.y() - g.top()) / row_h);
  if (row < 0 || row >= static_cast<int>(rows_.size())) return {};

  int hour = -1;
  if (pos.x() >= g.left() && pos.x() <= g.right()) {
    const qreal col_w = g.width() / 24.0;
    hour = std::clamp(static_cast<int>((pos.x() - g.left()) / col_w), 0, 23);
  }
  return {row, hour};
}

void DotMatrixHeatmapWidget::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);

  const ChartColors c = resolve_colors(this, accent_override_);
  const QRectF outer = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);
  p.setPen(QPen(c.border, 1.0));
  p.setBrush(c.surface);
  p.drawRoundedRect(outer, 8.0, 8.0);

  // Header.
  QFont title_font = font();
  title_font.setBold(true);
  p.setFont(title_font);
  p.setPen(c.text);
  p.drawText(QRectF(14.0, 8.0, outer.width() * 0.65, 22.0), Qt::AlignVCenter | Qt::AlignLeft,
             QStringLiteral("24h × Agents Activity Heatmap (%1)").arg(window_label_));

  Provenance overall = Provenance::Unknown;
  if (!rows_.empty()) {
    overall = rows_.front().provenance;
    for (const auto& r : rows_) {
      if (r.provenance == Provenance::Measured) {
        overall = Provenance::Measured;
        break;
      }
    }
  }
  draw_badge_right(p, outer.right() - 12.0, 19.0, provenance_label(overall),
                   provenance_fg(overall, c), provenance_bg(overall, c));

  const QRectF g = grid_rect();
  if (rows_.empty()) {
    p.setFont(font());
    p.setPen(c.muted);
    p.drawText(outer.adjusted(12.0, 36.0, -12.0, -12.0), Qt::AlignCenter,
               QStringLiteral("No hourly agent activity recorded."));
    return;
  }

  // Hour axis labels along top of grid.
  QFont axis_font = font();
  axis_font.setPointSizeF(std::max(7.5, font().pointSizeF() * 0.8));
  p.setFont(axis_font);
  p.setPen(c.muted);
  const qreal col_w = g.width() / 24.0;
  for (int h : {0, 4, 8, 12, 16, 20, 23}) {
    const qreal cx = g.left() + col_w * (static_cast<qreal>(h) + 0.5);
    p.drawText(QRectF(cx - 14.0, g.top() - 18.0, 28.0, 15.0), Qt::AlignCenter,
               QStringLiteral("%1").arg(h, 2, 10, QChar('0')));
  }

  int max_count = 0;
  for (const auto& r : rows_) {
    for (int v : r.hourly_counts) {
      max_count = std::max(max_count, v);
    }
  }

  const qreal row_h = g.height() / static_cast<qreal>(rows_.size());
  const qreal max_radius = std::clamp(std::min(col_w, row_h) * 0.36, 2.5, 8.0);
  const qreal empty_radius = std::max(1.5, max_radius * 0.28);

  QFont name_font = font();
  name_font.setPointSizeF(std::max(8.0, font().pointSizeF() * 0.85));
  const QFontMetricsF name_fm(name_font);

  for (size_t ri = 0; ri < rows_.size(); ++ri) {
    const auto& r = rows_[ri];
    const qreal y0 = g.top() + row_h * static_cast<qreal>(ri);
    const qreal cy = y0 + row_h * 0.5;
    const bool is_sel = (!selected_agent_.isEmpty() && r.agent_id == selected_agent_);
    const bool is_hover_row = (static_cast<int>(ri) == hovered_.row);

    if (is_sel || is_hover_row) {
      QColor hl = c.accent;
      hl.setAlpha(is_sel ? 36 : 20);
      p.setPen(Qt::NoPen);
      p.setBrush(hl);
      p.drawRoundedRect(QRectF(10.0, y0 + 1.0, outer.width() - 20.0, row_h - 2.0), 4.0, 4.0);
    }

    // Agent label on left.
    p.setFont(name_font);
    p.setPen(is_sel ? c.text : c.muted);
    const QString name = r.display_name.isEmpty() ? r.agent_id : r.display_name;
    const QString elided = name_fm.elidedText(name, Qt::ElideRight, 76.0);
    p.drawText(QRectF(12.0, y0, 78.0, row_h), Qt::AlignVCenter | Qt::AlignRight, elided);

    // 24 hourly dots.
    const QColor dot_base = accent_override_.isValid() ? accent_override_ : c.info;
    for (int h = 0; h < 24; ++h) {
      const qreal cx = g.left() + col_w * (static_cast<qreal>(h) + 0.5);
      const int count = std::max(0, r.hourly_counts[static_cast<size_t>(h)]);
      const bool is_hover_cell = (is_hover_row && hovered_.hour == h);

      if (count <= 0 || max_count <= 0) {
        QColor empty = c.border;
        empty.setAlpha(c.light ? 160 : 180);
        p.setPen(Qt::NoPen);
        p.setBrush(empty);
        p.drawEllipse(QPointF(cx, cy), empty_radius, empty_radius);
      } else {
        const qreal ratio = static_cast<qreal>(count) / static_cast<qreal>(max_count);
        const qreal radius = empty_radius + (max_radius - empty_radius) * (0.35 + 0.65 * ratio);
        QColor col = dot_base;
        col.setAlpha(static_cast<int>(std::lround(80.0 + 175.0 * ratio)));
        p.setPen(is_hover_cell ? QPen(c.text, 1.4) : Qt::NoPen);
        p.setBrush(col);
        p.drawEllipse(QPointF(cx, cy), radius, radius);
      }
    }
  }
}

void DotMatrixHeatmapWidget::mousePressEvent(QMouseEvent* event) {
  const HitCell hit = hit_test(event->position().toPoint());
  if (hit.row >= 0 && hit.row < static_cast<int>(rows_.size())) {
    const QString id = rows_[static_cast<size_t>(hit.row)].agent_id;
    if (event->button() == Qt::LeftButton) {
      selected_agent_ = id;
      update();
      emit agent_clicked(id);
      event->accept();
      return;
    }
    if (event->button() == Qt::RightButton) {
      emit agent_filter_requested(id);
      event->accept();
      return;
    }
  }
  QWidget::mousePressEvent(event);
}

void DotMatrixHeatmapWidget::mouseMoveEvent(QMouseEvent* event) {
  const HitCell hit = hit_test(event->position().toPoint());
  if (hit.row != hovered_.row || hit.hour != hovered_.hour) {
    hovered_ = hit;
    update();
  }
  if (hit.row >= 0 && hit.row < static_cast<int>(rows_.size())) {
    const auto& r = rows_[static_cast<size_t>(hit.row)];
    const QString name = r.display_name.isEmpty() ? r.agent_id : r.display_name;
    if (hit.hour >= 0 && hit.hour < 24) {
      const int cnt = r.hourly_counts[static_cast<size_t>(hit.hour)];
      const QString tip = QStringLiteral("%1 · %2:00 UTC · %3 event(s) (%4)")
                              .arg(name)
                              .arg(hit.hour, 2, 10, QChar('0'))
                              .arg(cnt)
                              .arg(provenance_label(r.provenance));
      QToolTip::showText(event->globalPosition().toPoint(), tip, this);
    } else {
      QToolTip::showText(event->globalPosition().toPoint(), name, this);
    }
  } else {
    QToolTip::hideText();
  }
}

void DotMatrixHeatmapWidget::leaveEvent(QEvent*) {
  if (hovered_.row != -1 || hovered_.hour != -1) {
    hovered_ = {};
    update();
  }
}


}  // namespace rp::dashboard::ui
