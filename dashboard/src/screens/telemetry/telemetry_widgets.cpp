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

SparklineWidget::SparklineWidget(QWidget* parent) : QWidget(parent) {
  setMinimumHeight(64);
}

void SparklineWidget::set_series(std::vector<double> values, std::string label) {
  values_ = std::move(values);
  label_ = std::move(label);
  update();
}

void SparklineWidget::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);
  const QRect r = rect().adjusted(6, 6, -6, -6);
  fill_panel(this, p, r);
  if (values_.size() < 2) {
    p.setPen(role_color(this, "muted"));
    p.drawText(r, Qt::AlignCenter, QStringLiteral("no data"));
    return;
  }
  double lo = values_.front(), hi = values_.front();
  for (double v : values_) {
    lo = std::min(lo, v);
    hi = std::max(hi, v);
  }
  const double span = hi - lo;
  const double sx = r.width() / static_cast<double>(values_.size() - 1);
  QPainterPath path;
  for (std::size_t i = 0; i < values_.size(); ++i) {
    const double x = r.left() + i * sx;
    const double t = span > 0 ? (values_[i] - lo) / span : 0.5;
    const double y = r.bottom() - t * r.height();
    if (i == 0) path.moveTo(x, y);
    else path.lineTo(x, y);
  }
  p.setPen(QPen(role_color(this, "info"), 1.6));
  p.drawPath(path);
  p.setPen(role_color(this, "muted"));
  p.drawText(r.adjusted(4, 2, -4, -2), Qt::AlignTop | Qt::AlignLeft,
             QString::fromStdString(label_));
}

HeatStripWidget::HeatStripWidget(QWidget* parent) : QWidget(parent) { setMinimumHeight(40); }

void HeatStripWidget::set_bins(std::vector<double> bins) {
  bins_ = std::move(bins);
  update();
}

void HeatStripWidget::paintEvent(QPaintEvent*) {
  QPainter p(this);
  const QRect r = rect().adjusted(6, 6, -6, -6);
  fill_panel(this, p, r);
  if (bins_.empty()) return;
  const QColor hot = role_color(this, "est");
  const QColor surface = role_color(this, "surface");
  const double bw = r.width() / static_cast<double>(bins_.size());
  for (std::size_t i = 0; i < bins_.size(); ++i) {
    const QColor c = blend_color(hot, surface, bins_[i]);
    p.fillRect(QRectF(r.left() + i * bw, r.top(), bw - 1.0, r.height()), c);
  }
}

FanChartWidget::FanChartWidget(QWidget* parent) : QWidget(parent) { setMinimumHeight(64); }

void FanChartWidget::set_bands(std::vector<FanBand> bands) {
  bands_ = std::move(bands);
  update();
}

void FanChartWidget::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);
  const QRect r = rect().adjusted(6, 6, -6, -6);
  fill_panel(this, p, r);
  if (bands_.empty()) {
    p.setPen(role_color(this, "muted"));
    p.drawText(r, Qt::AlignCenter, QStringLiteral("no data"));
    return;
  }
  double lo = bands_.front().lo, hi = bands_.front().hi;
  for (const auto& b : bands_) {
    lo = std::min(lo, b.lo);
    hi = std::max(hi, b.hi);
  }
  const double span = hi - lo;
  auto y_of = [&](double v) {
    const double t = span > 0 ? (v - lo) / span : 0.5;
    return r.bottom() - t * r.height();
  };
  const QColor band_color = role_color(this, "info");
  for (std::size_t i = bands_.size(); i-- > 0;) {
    const FanBand& b = bands_[i];
    const double alpha = 0.12 + 0.5 * (1.0 - static_cast<double>(i) / bands_.size());
    p.fillRect(QRectF(r.left(), y_of(b.hi), r.width(), y_of(b.lo) - y_of(b.hi)),
               QColor(band_color.red(), band_color.green(), band_color.blue(),
                      static_cast<int>(alpha * 255)));
  }
  p.setPen(QPen(role_color(this, "warn"), 1.6));
  p.drawLine(QPointF(r.left(), y_of(bands_.back().mid)), QPointF(r.right(), y_of(bands_.back().mid)));
}

CloudWidget::CloudWidget(QWidget* parent) : QWidget(parent) { setMinimumHeight(120); }

void CloudWidget::set_points(std::vector<Point2> points) {
  points_ = std::move(points);
  update();
}

void CloudWidget::rotate(double yaw_delta, double pitch_delta) {
  yaw_ += yaw_delta;
  pitch_ = std::clamp(pitch_ + pitch_delta, -1.5, 1.5);
  update();
}

void CloudWidget::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);
  const QRect r = rect().adjusted(6, 6, -6, -6);
  fill_panel(this, p, r);
  if (points_.empty()) {
    p.setPen(role_color(this, "muted"));
    p.drawText(r, Qt::AlignCenter, QStringLiteral("no points"));
    return;
  }
  double max_abs = 0.0;
  for (const auto& pt : points_) max_abs = std::max(max_abs, std::max(std::abs(pt.x), std::abs(pt.y)));
  const double scale = max_abs > 0 ? std::min(r.width(), r.height()) * 0.45 / max_abs : 1.0;
  const double cx = r.center().x(), cy = r.center().y();
  std::vector<std::pair<double, Point2>> sorted;
  for (const auto& pt : points_) sorted.push_back({pt.depth, pt});
  std::sort(sorted.begin(), sorted.end(),
            [](const auto& a, const auto& b) { return a.first > b.first; });
  const QColor c = role_color(this, "info");
  for (const auto& [depth, pt] : sorted) {
    const double t = std::clamp(0.5 + depth * 0.25, 0.05, 1.0);
    p.setPen(QPen(QColor(c.red(), c.green(), c.blue(), static_cast<int>(t * 255))));
    const double size = 1.5 + 2.5 * t;
    p.drawEllipse(QPointF(cx + pt.x * scale, cy + pt.y * scale), size, size);
  }
}

LiveLogWidget::LiveLogWidget(QWidget* parent) : QWidget(parent) { setMinimumHeight(80); }

void LiveLogWidget::set_events(std::vector<std::string> events) {
  events_ = std::move(events);
  update();
}

void LiveLogWidget::paintEvent(QPaintEvent*) {
  QPainter p(this);
  const QRect r = rect().adjusted(6, 6, -6, -6);
  fill_panel(this, p, r);
  p.setFont(QFont(QStringLiteral("Monospace"), 9));
  const int line_h = p.fontMetrics().height() + 2;
  const int max_lines = std::max(1, r.height() / line_h);
  const std::size_t begin = events_.size() > static_cast<std::size_t>(max_lines)
                                  ? events_.size() - max_lines
                                  : 0;
  const QColor err_color = role_color(this, "error");
  const QColor text_color = role_color(this, "text");
  int y = r.top() + p.fontMetrics().ascent() + 2;
  for (std::size_t i = begin; i < events_.size(); ++i) {
    const bool stale = events_[i].find("STALE") != std::string::npos;
    p.setPen(stale ? err_color : text_color);
    p.drawText(r.left() + 4, y, QString::fromStdString(events_[i]));
    y += line_h;
  }
}

SlotCardsWidget::SlotCardsWidget(QWidget* parent) : QWidget(parent) { setMinimumHeight(80); }

void SlotCardsWidget::set_slots(std::vector<GpuSlot> rows) {
  slots_ = std::move(rows);
  update();
}

void SlotCardsWidget::set_pulse(double phase) {
  pulse_ = std::clamp(phase, 0.0, 1.0);
  update();
}

void SlotCardsWidget::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);
  const QRect r = rect().adjusted(4, 4, -4, -4);
  if (slots_.empty()) {
    fill_panel(this, p, r);
    p.setPen(role_color(this, "muted"));
    p.drawText(r, Qt::AlignCenter, QStringLiteral("no GPU slot data"));
    return;
  }
  const QColor surface = role_color(this, "surface");
  const QColor border = role_color(this, "border");
  const QColor text_color = role_color(this, "text");
  const QColor muted_color = role_color(this, "muted");
  const QColor ok_color = role_color(this, "ok");
  const QColor warn_color = role_color(this, "warn");
  const QColor track_color = blend_color(border, surface, 0.5);
  const int n = static_cast<int>(slots_.size());
  const int card_w = std::max(90, r.width() / n);
  for (int i = 0; i < n; ++i) {
    const auto& slot = slots_[static_cast<std::size_t>(i)];
    QRect card(r.left() + i * card_w, r.top(), card_w - 4, r.height());
    const QColor edge = slot.held ? warn_color : ok_color;
    p.fillRect(card, surface);
    p.setPen(QPen(edge, slot.held ? 1.4 + 1.2 * pulse_ : 1.0));
    p.setBrush(Qt::NoBrush);
    p.drawRect(card);
    p.setFont(QFont(QStringLiteral("Monospace"), 8));
    p.setPen(text_color);
    p.drawText(card.adjusted(5, 3, -4, 0), Qt::AlignTop | Qt::AlignLeft,
               QStringLiteral("SLOT %1").arg(slot.index));
    p.setPen(edge);
    p.drawText(card.adjusted(5, 3, -4, 0), Qt::AlignTop | Qt::AlignRight,
               slot.held ? QStringLiteral("HELD") : QStringLiteral("FREE"));
    p.setPen(muted_color);
    QString where = QStringLiteral("cuda %1").arg(QString::fromStdString(slot.remote ? "remote" : "?"));
    if (!slot.remote) where = QStringLiteral("local");
    p.drawText(card.adjusted(5, 18, -4, 0), Qt::AlignTop | Qt::AlignLeft, where);
    // Utilisation bar.
    const QRect bar(card.left() + 5, card.top() + 36, card.width() - 10, 7);
    p.fillRect(bar, track_color);
    if (slot.gpu_use >= 0.0) {
      const double t = std::clamp(slot.gpu_use / 100.0, 0.0, 1.0);
      p.fillRect(QRectF(bar.left(), bar.top(), bar.width() * t, bar.height()),
                 blend_color(warn_color, ok_color, t));
    }
    p.setPen(text_color);
    p.drawText(card.adjusted(5, 45, -4, 0), Qt::AlignTop | Qt::AlignLeft,
               slot.gpu_use < 0.0 ? QStringLiteral("GPU ?")
                                  : QStringLiteral("GPU %1%").arg(QString::number(slot.gpu_use, 'f', 0)));
    p.setPen(muted_color);
    QString who = slot.held
                      ? QStringLiteral("%1 %2")
                            .arg(QString::fromStdString(slot.holder.empty() ? "unknown" : slot.holder),
                                 QString::fromStdString(format_age(slot.age_minutes)))
                      : QStringLiteral("ready");
    if (slot.held && !slot.purpose.empty())
      who += QStringLiteral(" · ") + QString::fromStdString(slot.purpose);
    p.drawText(card.adjusted(5, 58, -4, -2), Qt::AlignTop | Qt::AlignLeft, who);
  }
}

PulseDot::PulseDot(QWidget* parent) : QWidget(parent) {
  setMinimumSize(18, 18);
  setMaximumSize(18, 18);
}

void PulseDot::set_active(bool active) {
  active_ = active;
  update();
}

void PulseDot::set_phase(double phase) {
  phase_ = std::clamp(phase, 0.0, 1.0);
  update();
}

void PulseDot::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);
  const QPointF c = rect().center();
  const double t = active_ ? 0.35 + 0.65 * (0.5 + 0.5 * std::sin(phase_ * 2.0 * M_PI)) : 0.25;
  const QColor base = role_color(this, active_ ? "info" : "muted");
  p.setPen(Qt::NoPen);
  p.setBrush(QColor(base.red(), base.green(), base.blue(), static_cast<int>(70 * t)));
  p.drawEllipse(c, 7.5, 7.5);
  p.setBrush(QColor(base.red(), base.green(), base.blue(), static_cast<int>(235 * t + 20)));
  p.drawEllipse(c, 3.5, 3.5);
}

}  // namespace rp::dashboard::telemetry
