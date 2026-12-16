// Internal painting helpers shared by the hub_charts*.cpp files.
#pragma once

#include "ui/charts/hub_charts.hpp"

#include <QFont>
#include <QFontMetrics>
#include <QPainter>
#include <QPen>
#include <QVariant>

#include <algorithm>
#include <cmath>
#include <string>

#include "core/theme.hpp"

namespace rp::dashboard::ui {
namespace detail_hub_charts {

struct ChartColors {
  QColor bg;
  QColor surface;
  QColor border;
  QColor text;
  QColor muted;
  QColor accent;
  QColor ok;
  QColor warn;
  QColor error;
  QColor info;
  QColor estimated;
  bool light = false;
};

inline ChartColors resolve_colors(const QWidget* widget, const QColor& accent_override) {
  std::string theme_id;
  for (const QWidget* w = widget; w; w = w->parentWidget()) {
    const QVariant v = w->property("theme_id");
    if (v.isValid() && !v.toString().isEmpty()) {
      theme_id = v.toString().toStdString();
      break;
    }
  }
  const auto& p = rp::dashboard::palette_for(theme_id.empty() ? "obsidian" : theme_id);
  ChartColors c;
  c.bg = QColor(p.bg);
  c.surface = QColor(p.bg_raised);
  c.border = QColor(p.border);
  c.text = QColor(p.text);
  c.muted = QColor(p.text_muted);
  c.accent = accent_override.isValid() ? accent_override : QColor(p.accent);
  c.ok = QColor(p.ok);
  c.warn = QColor(p.warn);
  c.error = QColor(p.error);
  c.info = QColor(p.info);
  c.light = (c.bg.lightness() > 140);
  c.estimated = c.light ? QColor(QStringLiteral("#7c3aed")) : QColor(QStringLiteral("#a855f7"));

  if (widget) {
    const QColor prop_accent = widget->property("accent_color").value<QColor>();
    if (!accent_override.isValid() && prop_accent.isValid()) {
      c.accent = prop_accent;
    }
  }
  return c;
}

inline QColor provenance_fg(Provenance p, const ChartColors& c) {
  switch (p) {
    case Provenance::Measured:
      return c.info;
    case Provenance::Estimated:
      return c.estimated;
    case Provenance::Unknown:
      return c.muted;
  }
  return c.muted;
}

inline QColor provenance_bg(Provenance p, const ChartColors& c) {
  QColor base = provenance_fg(p, c);
  base.setAlpha(c.light ? 36 : 48);
  return base;
}

inline void draw_badge_right(QPainter& painter, qreal right_x, qreal center_y, const QString& text,
                      const QColor& fg, const QColor& bg) {
  QFont f = painter.font();
  f.setBold(true);
  f.setPointSizeF(std::max(7.0, f.pointSizeF() * 0.78));
  painter.setFont(f);
  const QFontMetricsF fm(f);
  const qreal pad_x = 7.0;
  const qreal pad_y = 2.0;
  const qreal w = fm.horizontalAdvance(text) + pad_x * 2.0;
  const qreal h = fm.height() + pad_y * 2.0;
  const QRectF rect(right_x - w, center_y - h * 0.5, w, h);
  painter.save();
  painter.setPen(QPen(fg, 1.0));
  painter.setBrush(bg);
  painter.drawRoundedRect(rect, h * 0.5, h * 0.5);
  painter.setPen(fg);
  painter.drawText(rect, Qt::AlignCenter, text);
  painter.restore();
}

inline bool is_valid_window(const QString& w) {
  return w == QStringLiteral("1h") || w == QStringLiteral("24h") || w == QStringLiteral("7d") ||
         w == QStringLiteral("30d") || w == QStringLiteral("all");
}

inline Qt::PenStyle provenance_pen_style(Provenance p) {
  switch (p) {
    case Provenance::Measured:
      return Qt::SolidLine;
    case Provenance::Estimated:
      return Qt::DashLine;
    case Provenance::Unknown:
      return Qt::DotLine;
  }
  return Qt::DotLine;
}

inline QPointF quad_point(const QPointF& p0, const QPointF& ctrl, const QPointF& p1, qreal t) {
  const qreal u = 1.0 - t;
  return u * u * p0 + 2.0 * u * t * ctrl + t * t * p1;
}

inline QPointF edge_control_point(const QPointF& a, const QPointF& b, int index_offset) {
  const QPointF mid = (a + b) * 0.5;
  const QPointF d = b - a;
  const qreal len = std::hypot(d.x(), d.y());
  if (len < 1e-3) return mid;
  const QPointF perp(-d.y() / len, d.x() / len);
  const qreal bend = std::clamp(len * 0.16, 14.0, 38.0) * (index_offset % 2 == 0 ? 1.0 : -1.0);
  return mid + perp * bend;
}

// Defined in hub_charts_orion.cpp: it owns the swatch tables.
QColor agent_palette_color(size_t idx, const ChartColors& c);

}  // namespace detail_hub_charts
}  // namespace rp::dashboard::ui
