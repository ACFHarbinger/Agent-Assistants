// Painting helpers shared by the telemetry_widgets*.cpp parts.
#pragma once

#include <QColor>
#include <QPainter>
#include <QPen>
#include <QRect>

#include "telemetry_theme.hpp"

namespace rp::dashboard::telemetry::detail_telemetry_widgets {

inline QColor qc(theme::Rgb c) { return QColor(c.r, c.g, c.b); }

inline void fill_panel(QPainter& p, const QRect& r) {
  p.fillRect(r, qc(theme::kPanel));
  p.setPen(QPen(qc(theme::kGrid), 1));
  for (int x = r.left(); x <= r.right(); x += 24) p.drawLine(x, r.top(), x, r.bottom());
  for (int y = r.top(); y <= r.bottom(); y += 24) p.drawLine(r.left(), y, r.right(), y);
}

}  // namespace rp::dashboard::telemetry::detail_telemetry_widgets
