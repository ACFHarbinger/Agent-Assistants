// Painted telemetry widgets: sparkline, heat strip, fan chart, 3D cloud, live log.

#include "telemetry_widgets.hpp"

#include <QColor>
#include <QFont>
#include <QPainter>
#include <QPainterPath>
#include <QPen>

#include <algorithm>
#include <cmath>

#include "telemetry_theme.hpp"
#include "telemetry_widgets_detail.hpp"

namespace rp::dashboard::telemetry {

using detail_telemetry_widgets::fill_panel;
using detail_telemetry_widgets::qc;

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
  fill_panel(p, r);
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
  if (!any) {
    p.setPen(qc(theme::kDimText));
    p.drawText(r, Qt::AlignCenter, QStringLiteral("no data"));
    return;
  }
  const double xspan = xhi > xlo ? xhi - xlo : 1.0;
  const double yspan = yhi > ylo ? yhi - ylo : 1.0;
  const double pad = yspan * 0.08;
  const auto x_of = [&](double x) { return r.left() + (x - xlo) / xspan * r.width(); };
  const auto y_of = [&](double y) { return r.bottom() - (y - ylo + pad) / (yspan + 2 * pad) * r.height(); };
  p.setFont(QFont(QStringLiteral("Monospace"), 7));
  p.setPen(QPen(qc(theme::kGrid), 1, Qt::DotLine));
  for (int i = 0; i <= 4; ++i) {
    const double fy = r.top() + r.height() * i / 4.0;
    p.drawLine(QPointF(r.left(), fy), QPointF(r.right(), fy));
  }
  p.setPen(qc(theme::kDimText));
  p.drawText(r.adjusted(2, 2, -2, -2), Qt::AlignTop | Qt::AlignLeft,
             QString::fromStdString(y_label_));
  p.drawText(r.adjusted(2, 2, -2, -2), Qt::AlignBottom | Qt::AlignRight,
             QString::fromStdString(x_label_));
  const double scan_x = scan_ >= 0.0 && scan_ <= 1.0 ? r.left() + scan_ * r.width() : -1.0;
  int legend = 0;
  for (const auto& s : series_) {
    const QColor c = qc(s.color);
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
        p.setPen(QPen(qc(theme::kAmber), 1.0));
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
    p.setPen(qc(theme::kText));
    p.drawText(QRectF(r.right() - 86, r.top() + 2 + legend * 12, 86, 12), Qt::AlignLeft | Qt::AlignVCenter,
               QString::fromStdString(s.label));
    ++legend;
  }
  if (scan_x >= 0.0) {
    p.setPen(QPen(QColor(qc(theme::kCyan).red(), qc(theme::kCyan).green(),
                         qc(theme::kCyan).blue(), 110), 1.0));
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
  fill_panel(p, r);
  if (bars_.empty()) {
    p.setPen(qc(theme::kDimText));
    p.drawText(r, Qt::AlignCenter, QStringLiteral("no parameter importance"));
    return;
  }
  double hi = 0.0;
  for (const auto& b : bars_) hi = std::max(hi, b.value);
  if (hi <= 0.0) hi = 1.0;
  p.setFont(QFont(QStringLiteral("Monospace"), 8));
  const int row_h = std::max(14, r.height() / static_cast<int>(bars_.size() + 1));
  const int label_w = std::min(r.width() / 2, 190);
  int y = r.top() + 2;
  for (std::size_t i = 0; i < bars_.size(); ++i) {
    const auto& b = bars_[i];
    const QColor c = qc(theme::blend(theme::kMagenta, theme::kCyan,
                                    static_cast<double>(i) / std::max<std::size_t>(1, bars_.size())));
    const int bar_x = r.left() + 4 + label_w;
    const int bar_w = std::max(2, r.width() - label_w - 64);
    p.setPen(qc(theme::kText));
    p.drawText(QRect(r.left() + 4, y, label_w, row_h), Qt::AlignLeft | Qt::AlignVCenter,
               QString::fromStdString(b.label));
    p.fillRect(QRect(bar_x, y + 3, bar_w, row_h - 7), qc(theme::blend(theme::kPanel, theme::kGrid, 0.6)));
    p.fillRect(QRect(bar_x, y + 3, static_cast<int>(bar_w * (b.value / hi)), row_h - 7), c);
    p.setPen(qc(theme::kDimText));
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
  fill_panel(p, r);
  if (points_.empty()) {
    p.setPen(qc(theme::kDimText));
    p.drawText(r, Qt::AlignCenter, QStringLiteral("no pareto front"));
    return;
  }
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
  p.setPen(QPen(qc(theme::kGrid), 1, Qt::DotLine));
  for (int i = 0; i <= 4; ++i) {
    const double fx = r.left() + r.width() * i / 4.0;
    const double fy = r.top() + r.height() * i / 4.0;
    p.drawLine(QPointF(fx, r.top()), QPointF(fx, r.bottom()));
    p.drawLine(QPointF(r.left(), fy), QPointF(r.right(), fy));
  }
  p.setFont(QFont(QStringLiteral("Monospace"), 7));
  p.setPen(qc(theme::kDimText));
  p.drawText(r.adjusted(2, 2, -2, -2), Qt::AlignTop | Qt::AlignLeft,
             QString::fromStdString(y_label_));
  p.drawText(r.adjusted(2, 2, -2, -2), Qt::AlignBottom | Qt::AlignRight,
             QString::fromStdString(x_label_));
  for (const auto& pt : points_) {
    const QPointF pos(x_of(pt.x), y_of(pt.y));
    if (pt.highlight) {
      p.setPen(QPen(qc(theme::kAmber), 1.2));
      p.setBrush(QColor(qc(theme::kCyan).red(), qc(theme::kCyan).green(),
                        qc(theme::kCyan).blue(), 190));
      p.drawEllipse(pos, 4.0, 4.0);
      p.setBrush(Qt::NoBrush);
      p.drawEllipse(pos, 6.5, 6.5);
      p.setPen(qc(theme::kText));
      p.drawText(QPointF(pos.x() + 8, pos.y() - 4), QString::fromStdString(pt.label));
    } else {
      p.setPen(Qt::NoPen);
      p.setBrush(QColor(qc(theme::kMagenta).red(), qc(theme::kMagenta).green(),
                        qc(theme::kMagenta).blue(), 120));
      p.drawEllipse(pos, 2.5, 2.5);
    }
  }
}

}  // namespace rp::dashboard::telemetry
