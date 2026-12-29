// Painted telemetry widgets: sparkline, heat strip, fan chart, 3D cloud, live log.

#include "telemetry_widgets.hpp"

#include <QColor>
#include <QFont>
#include <QPainter>
#include <QPainterPath>
#include <QPen>

#include <algorithm>
#include <cmath>

#include "telemetry_widgets_detail.hpp"

namespace rp::dashboard::telemetry {

using detail_telemetry_widgets::blend_color;
using detail_telemetry_widgets::fill_panel;
using detail_telemetry_widgets::role_color;

// --- lane 27 widgets --------------------------------------------------------

LineChartWidget::LineChartWidget(QWidget* parent) : QWidget(parent) { setMinimumHeight(110); }

void LineChartWidget::set_series(std::vector<PlotSeries> series, std::string x_label,
                                 std::string y_label) {
  series_ = std::move(series);
  x_label_ = std::move(x_label);
  y_label_ = std::move(y_label);
  update();
}

void LineChartWidget::set_scan(double phase) {
  scan_ = phase;
  update();
}

void LineChartWidget::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);
  const QRect r = rect().adjusted(8, 8, -8, -8);
  fill_panel(this, p, r);
  bool any = false;
  double xlo = 0, xhi = 1, ylo = 0, yhi = 1;
  for (const auto& s : series_) {
    for (double x : s.xs) {
      if (!any) xlo = xhi = x;
      xlo = std::min(xlo, x);
      xhi = std::max(xhi, x);
      any = true;
    }
    for (double y : s.ys) {
      if (s.ys.size() == 0) continue;
      if (s.ys.size() == 1 && !any) ylo = yhi = y;
      ylo = std::min(ylo, y);
      yhi = std::max(yhi, y);
    }
  }
  const QColor muted_color = role_color(this, "muted");
  if (!any) {
    p.setPen(muted_color);
    p.drawText(r, Qt::AlignCenter, QStringLiteral("no data"));
    return;
  }
  const QColor border_color = role_color(this, "border");
  const QColor text_color = role_color(this, "text");
  const QColor warn_color = role_color(this, "warn");
  const QColor info_color = role_color(this, "info");
  const double xspan = xhi > xlo ? xhi - xlo : 1.0;
  const double yspan = yhi > ylo ? yhi - ylo : 1.0;
  const double pad = yspan * 0.08;
  const auto x_of = [&](double x) { return r.left() + (x - xlo) / xspan * r.width(); };
  const auto y_of = [&](double y) { return r.bottom() - (y - ylo + pad) / (yspan + 2 * pad) * r.height(); };
  p.setFont(QFont(QStringLiteral("Monospace"), 7));
  p.setPen(QPen(border_color, 1, Qt::DotLine));
  for (int i = 0; i <= 4; ++i) {
    const double fy = r.top() + r.height() * i / 4.0;
    p.drawLine(QPointF(r.left(), fy), QPointF(r.right(), fy));
  }
  p.setPen(muted_color);
  p.drawText(r.adjusted(2, 2, -2, -2), Qt::AlignTop | Qt::AlignLeft,
             QString::fromStdString(y_label_));
  p.drawText(r.adjusted(2, 2, -2, -2), Qt::AlignBottom | Qt::AlignRight,
             QString::fromStdString(x_label_));
  const double scan_x = scan_ >= 0.0 && scan_ <= 1.0 ? r.left() + scan_ * r.width() : -1.0;
  int legend = 0;
  for (const auto& s : series_) {
    const QColor c = ui::theme_color(
        this, QString::fromStdString(s.color_token.empty() ? std::string("info") : s.color_token));
    QPainterPath path;
    bool first = true;
    for (std::size_t i = 0; i < s.xs.size() && i < s.ys.size(); ++i) {
      const QPointF pt(x_of(s.xs[i]), y_of(s.ys[i]));
      if (first) {
        path.moveTo(pt);
        first = false;
      } else {
        path.lineTo(pt);
      }
    }
    p.setPen(QPen(c, 1.6));
    p.drawPath(path);
    p.setBrush(c);
    p.setPen(Qt::NoPen);
    for (std::size_t i = 0; i < s.xs.size() && i < s.ys.size(); ++i) {
      const QPointF pt(x_of(s.xs[i]), y_of(s.ys[i]));
      p.drawEllipse(pt, 2.2, 2.2);
      if (scan_x >= 0.0 && std::abs(pt.x() - scan_x) < 6.0) {
        p.setPen(QPen(warn_color, 1.0));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(pt, 4.5, 4.5);
        p.setBrush(c);
        p.setPen(Qt::NoPen);
      }
    }
    p.setBrush(Qt::NoBrush);
    // Legend chip.
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    p.drawRect(QRectF(r.right() - 96, r.top() + 6 + legend * 12, 6, 6));
    p.setPen(text_color);
    p.drawText(QRectF(r.right() - 86, r.top() + 2 + legend * 12, 86, 12), Qt::AlignLeft | Qt::AlignVCenter,
               QString::fromStdString(s.label));
    ++legend;
  }
  if (scan_x >= 0.0) {
    p.setPen(QPen(QColor(info_color.red(), info_color.green(), info_color.blue(), 110), 1.0));
    p.drawLine(QPointF(scan_x, r.top()), QPointF(scan_x, r.bottom()));
  }
}

BarChartWidget::BarChartWidget(QWidget* parent) : QWidget(parent) { setMinimumHeight(100); }

void BarChartWidget::set_bars(std::vector<Bar> bars) {
  bars_ = std::move(bars);
  update();
}

void BarChartWidget::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);
  const QRect r = rect().adjusted(8, 8, -8, -8);
  fill_panel(this, p, r);
  const QColor muted_color = role_color(this, "muted");
  if (bars_.empty()) {
    p.setPen(muted_color);
    p.drawText(r, Qt::AlignCenter, QStringLiteral("no parameter importance"));
    return;
  }
  const QColor surface = role_color(this, "surface");
  const QColor border = role_color(this, "border");
  const QColor text_color = role_color(this, "text");
  const QColor info_color = role_color(this, "info");
  const QColor est_color = role_color(this, "est");
  const QColor track_color = blend_color(border, surface, 0.5);
  double hi = 0.0;
  for (const auto& b : bars_) hi = std::max(hi, b.value);
  if (hi <= 0.0) hi = 1.0;
  p.setFont(QFont(QStringLiteral("Monospace"), 8));
  const int row_h = std::max(14, r.height() / static_cast<int>(bars_.size() + 1));
  const int label_w = std::min(r.width() / 2, 190);
  int y = r.top() + 2;
  for (std::size_t i = 0; i < bars_.size(); ++i) {
    const auto& b = bars_[i];
    const QColor c = blend_color(est_color, info_color,
                                 static_cast<double>(i) / std::max<std::size_t>(1, bars_.size()));
    const int bar_x = r.left() + 4 + label_w;
    const int bar_w = std::max(2, r.width() - label_w - 64);
    p.setPen(text_color);
    p.drawText(QRect(r.left() + 4, y, label_w, row_h), Qt::AlignLeft | Qt::AlignVCenter,
               QString::fromStdString(b.label));
    p.fillRect(QRect(bar_x, y + 3, bar_w, row_h - 7), track_color);
    p.fillRect(QRect(bar_x, y + 3, static_cast<int>(bar_w * (b.value / hi)), row_h - 7), c);
    p.setPen(muted_color);
    p.drawText(QRect(bar_x + bar_w + 4, y, 56, row_h), Qt::AlignLeft | Qt::AlignVCenter,
               QString::number(b.value, 'f', 3));
    y += row_h;
  }
}

ScatterWidget::ScatterWidget(QWidget* parent) : QWidget(parent) { setMinimumHeight(110); }

void ScatterWidget::set_points(std::vector<Point> points, std::string x_label,
                               std::string y_label) {
  points_ = std::move(points);
  x_label_ = std::move(x_label);
  y_label_ = std::move(y_label);
  update();
}

void ScatterWidget::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);
  const QRect r = rect().adjusted(8, 8, -8, -8);
  fill_panel(this, p, r);
  const QColor muted_color = role_color(this, "muted");
  if (points_.empty()) {
    p.setPen(muted_color);
    p.drawText(r, Qt::AlignCenter, QStringLiteral("no pareto front"));
    return;
  }
  const QColor border_color = role_color(this, "border");
  const QColor text_color = role_color(this, "text");
  const QColor warn_color = role_color(this, "warn");
  const QColor info_color = role_color(this, "info");
  const QColor est_color = role_color(this, "est");
  double xlo = points_[0].x, xhi = points_[0].x, ylo = points_[0].y, yhi = points_[0].y;
  for (const auto& pt : points_) {
    xlo = std::min(xlo, pt.x);
    xhi = std::max(xhi, pt.x);
    ylo = std::min(ylo, pt.y);
    yhi = std::max(yhi, pt.y);
  }
  const double xspan = xhi > xlo ? xhi - xlo : 1.0;
  const double yspan = yhi > ylo ? yhi - ylo : 1.0;
  const auto x_of = [&](double x) { return r.left() + (x - xlo) / xspan * r.width(); };
  const auto y_of = [&](double y) { return r.bottom() - (y - ylo) / yspan * r.height(); };
  p.setPen(QPen(border_color, 1, Qt::DotLine));
  for (int i = 0; i <= 4; ++i) {
    const double fx = r.left() + r.width() * i / 4.0;
    const double fy = r.top() + r.height() * i / 4.0;
    p.drawLine(QPointF(fx, r.top()), QPointF(fx, r.bottom()));
    p.drawLine(QPointF(r.left(), fy), QPointF(r.right(), fy));
  }
  p.setFont(QFont(QStringLiteral("Monospace"), 7));
  p.setPen(muted_color);
  p.drawText(r.adjusted(2, 2, -2, -2), Qt::AlignTop | Qt::AlignLeft,
             QString::fromStdString(y_label_));
  p.drawText(r.adjusted(2, 2, -2, -2), Qt::AlignBottom | Qt::AlignRight,
             QString::fromStdString(x_label_));
  for (const auto& pt : points_) {
    const QPointF pos(x_of(pt.x), y_of(pt.y));
    if (pt.highlight) {
      p.setPen(QPen(warn_color, 1.2));
      p.setBrush(QColor(info_color.red(), info_color.green(), info_color.blue(), 190));
      p.drawEllipse(pos, 4.0, 4.0);
      p.setBrush(Qt::NoBrush);
      p.drawEllipse(pos, 6.5, 6.5);
      p.setPen(text_color);
      p.drawText(QPointF(pos.x() + 8, pos.y() - 4), QString::fromStdString(pt.label));
    } else {
      p.setPen(Qt::NoPen);
      p.setBrush(QColor(est_color.red(), est_color.green(), est_color.blue(), 120));
      p.drawEllipse(pos, 2.5, 2.5);
    }
  }
}

}  // namespace rp::dashboard::telemetry
