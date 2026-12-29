// Painting helpers shared by the telemetry_widgets*.cpp parts.
#pragma once

#include <QColor>
#include <QPainter>
#include <QPen>
#include <QRect>
#include <QWidget>

#include <algorithm>

#include "ui/theme/theme_colors.hpp"

namespace rp::dashboard::telemetry::detail_telemetry_widgets {

inline QColor role_color(const QWidget* w, const char* token) {
  return ui::theme_color(w, QString::fromLatin1(token));
}

inline QColor blend_color(const QColor& fg, const QColor& bg, double alpha) {
  const double a = std::clamp(alpha, 0.0, 1.0);
  return QColor(static_cast<int>(fg.red() * a + bg.red() * (1.0 - a)),
                static_cast<int>(fg.green() * a + bg.green() * (1.0 - a)),
                static_cast<int>(fg.blue() * a + bg.blue() * (1.0 - a)));
}

inline void fill_panel(const QWidget* w, QPainter& p, const QRect& r) {
  const QColor surface = role_color(w, "surface");
  const QColor border = role_color(w, "border");
  const QColor grid = blend_color(border, surface, 0.55);
  p.fillRect(r, surface);
  p.setPen(QPen(grid, 1));
  for (int x = r.left() + 24; x < r.right(); x += 24) p.drawLine(x, r.top(), x, r.bottom());
  for (int y = r.top() + 24; y < r.bottom(); y += 24) p.drawLine(r.left(), y, r.right(), y);
  p.setPen(QPen(border, 1));
  p.setBrush(Qt::NoBrush);
  p.drawRect(r);
}

}  // namespace rp::dashboard::telemetry::detail_telemetry_widgets
