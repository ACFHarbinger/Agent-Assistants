#include "screens/cast/cast_radar.hpp"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

#include "screens/cast/cast_theme.hpp"

namespace rp::dashboard::cast {
namespace {

QPointF vertex(const QPointF& centre, double radius, int index, int count, double score) {
  const double angle = -M_PI / 2 + (2 * M_PI * index) / std::max(1, count);
  const double r = radius * std::clamp(score, 0.0, 1.0);
  return {centre.x() + r * std::cos(angle), centre.y() + r * std::sin(angle)};
}

QPainterPath polygon(const QPointF& centre, double radius, const std::vector<RadarAxis>& axes) {
  QPainterPath path;
  if (axes.empty()) return path;
  for (size_t i = 0; i < axes.size(); ++i) {
    const double score = axes[i].score.value_or(0.0);
    const QPointF p = vertex(centre, radius, static_cast<int>(i), static_cast<int>(axes.size()), score);
    if (i == 0) path.moveTo(p);
    else path.lineTo(p);
  }
  path.closeSubpath();
  return path;
}

}  // namespace

RadarChart::RadarChart(QWidget* parent) : QWidget(parent) {
  setAccessibleName(QStringLiteral("Cast radar"));
}

void RadarChart::set_radar(const Radar& radar) {
  radar_ = radar;
  update();
}

void RadarChart::set_selected(const QString& id) {
  selected_ = id;
  update();
}

void RadarChart::paintEvent(QPaintEvent*) {
  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing);
  const Colors colors = theme_colors(this);
  painter.fillRect(rect(), colors.surface);
  const auto& axes = radar_.subject.axes;
  if (axes.empty()) {
    painter.setPen(colors.muted);
    painter.drawText(rect(), Qt::AlignCenter, QStringLiteral("Select a character to draw the radar"));
    return;
  }
  const QPointF centre(width() / 2.0, height() / 2.0 + 6);
  const double radius = std::min(width(), height()) * 0.32;
  painter.setPen(QPen(colors.border, 1));
  for (int ring = 1; ring <= 4; ++ring) {
    painter.drawEllipse(centre, radius * ring / 4.0, radius * ring / 4.0);
  }
  for (size_t i = 0; i < axes.size(); ++i) {
    const QPointF tip = vertex(centre, radius, static_cast<int>(i), static_cast<int>(axes.size()), 1.0);
    painter.drawLine(centre, tip);
    painter.setPen(colors.muted);
    painter.drawText(QRectF(tip.x() - 40, tip.y() - 10, 80, 20), Qt::AlignCenter, axes[i].label);
    painter.setPen(QPen(colors.border, 1));
  }
  if (!radar_.neighbour_mean.empty()) {
    painter.setPen(QPen(colors.info, 2));
    painter.setBrush(QColor(colors.info.red(), colors.info.green(), colors.info.blue(), 40));
    painter.drawPath(polygon(centre, radius, radar_.neighbour_mean));
  }
  painter.setPen(QPen(colors.accent, 2));
  painter.setBrush(QColor(colors.accent.red(), colors.accent.green(), colors.accent.blue(), 50));
  painter.drawPath(polygon(centre, radius, axes));
}

void RadarChart::mouseReleaseEvent(QMouseEvent* event) {
  if (radar_.subject.id.isEmpty()) return;
  const auto& axes = radar_.subject.axes;
  if (axes.empty()) return;
  const QPointF centre(width() / 2.0, height() / 2.0 + 6);
  int best = 0;
  double best_d = 1e9;
  for (size_t i = 0; i < axes.size(); ++i) {
    const QPointF tip = vertex(centre, std::min(width(), height()) * 0.32, static_cast<int>(i),
                               static_cast<int>(axes.size()), 1.0);
    const double d = std::hypot(event->position().x() - tip.x(), event->position().y() - tip.y());
    if (d < best_d) {
      best_d = d;
      best = static_cast<int>(i);
    }
  }
  emit region_picked(radar_.subject.id, axes[static_cast<size_t>(best)].path);
}

}  // namespace rp::dashboard::cast
