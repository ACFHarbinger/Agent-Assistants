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

namespace {

void draw_provenance_pill(QPainter& painter, const QPointF& center, Provenance provenance,
                          const ChartColors& colors) {
  const QString text = provenance_label(provenance);
  QFont f = painter.font();
  f.setBold(true);
  f.setPointSizeF(std::max(7.0, f.pointSizeF() * 0.78));
  painter.setFont(f);
  const QFontMetricsF fm(f);
  const qreal pad_x = 7.0;
  const qreal pad_y = 2.5;
  const qreal w = fm.horizontalAdvance(text) + pad_x * 2.0;
  const qreal h = fm.height() + pad_y * 2.0;
  const QRectF rect(center.x() - w * 0.5, center.y() - h * 0.5, w, h);

  const QColor fg = provenance_fg(provenance, colors);
  const QColor bg = provenance_bg(provenance, colors);

  painter.save();
  painter.setPen(QPen(fg, 1.0));
  painter.setBrush(bg);
  painter.drawRoundedRect(rect, h * 0.5, h * 0.5);
  painter.setPen(fg);
  painter.drawText(rect, Qt::AlignCenter, text);
  painter.restore();
}

QString format_compact_int(int64_t value) {
  const double v = static_cast<double>(value);
  if (std::abs(v) >= 1'000'000.0) {
    return QString::number(v / 1'000'000.0, 'f', 1) + QStringLiteral("M");
  }
  if (std::abs(v) >= 1'000.0) {
    return QString::number(v / 1'000.0, 'f', 1) + QStringLiteral("k");
  }
  return QString::number(value);
}

}  // namespace

QString provenance_label(Provenance provenance) {
  switch (provenance) {
    case Provenance::Measured:
      return QStringLiteral("MEASURED");
    case Provenance::Estimated:
      return QStringLiteral("ESTIMATED");
    case Provenance::Unknown:
      return QStringLiteral("UNKNOWN");
  }
  return QStringLiteral("UNKNOWN");
}

QString provenance_property_value(Provenance provenance) {
  switch (provenance) {
    case Provenance::Measured:
      return QStringLiteral("measured");
    case Provenance::Estimated:
      return QStringLiteral("estimated");
    case Provenance::Unknown:
      return QStringLiteral("unknown");
  }
  return QStringLiteral("unknown");
}

// ============================================================================ RadialGaugeWidget

RadialGaugeWidget::RadialGaugeWidget(QWidget* parent) : QWidget(parent) {
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  setProperty("provenance", provenance_property_value(provenance_));
}

void RadialGaugeWidget::set_value(double percent) {
  value_ = std::clamp(std::isfinite(percent) ? percent : 0.0, 0.0, 100.0);
  unknown_ = false;
  update_tooltip();
  update();
}

void RadialGaugeWidget::set_unknown(bool unknown) {
  unknown_ = unknown;
  if (unknown_) {
    set_provenance(Provenance::Unknown);
  }
  update_tooltip();
  update();
}

void RadialGaugeWidget::set_label(const QString& label) {
  label_ = label;
  update_tooltip();
  update();
}

void RadialGaugeWidget::set_sublabel(const QString& sublabel) {
  sublabel_ = sublabel;
  update_tooltip();
  update();
}

void RadialGaugeWidget::set_value_text(const QString& text) {
  value_text_ = text;
  update_tooltip();
  update();
}

void RadialGaugeWidget::set_provenance(Provenance provenance) {
  provenance_ = provenance;
  setProperty("provenance", provenance_property_value(provenance_));
  update_tooltip();
  update();
}

void RadialGaugeWidget::set_accent_color(const QColor& color) {
  accent_override_ = color;
  update();
}

void RadialGaugeWidget::update_tooltip() {
  const QString val = unknown_ ? QStringLiteral("n/a")
                               : (value_text_.isEmpty()
                                      ? QStringLiteral("%1%").arg(static_cast<int>(std::lround(value_)))
                                      : value_text_);
  QString tip = QStringLiteral("%1: %2 (%3)").arg(label_.isEmpty() ? QStringLiteral("Metric") : label_, val,
                                                  provenance_label(provenance_));
  if (!sublabel_.isEmpty()) {
    tip += QStringLiteral("\n") + sublabel_;
  }
  setToolTip(tip);
}

QSize RadialGaugeWidget::sizeHint() const { return {156, 168}; }
QSize RadialGaugeWidget::minimumSizeHint() const { return {120, 132}; }

void RadialGaugeWidget::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);

  const ChartColors c = resolve_colors(this, accent_override_);
  const QRectF bounds = rect().adjusted(6, 4, -6, -4);
  const qreal sub_h = sublabel_.isEmpty() ? 0.0 : 18.0;
  const qreal pill_h = 20.0;
  const qreal avail_h = std::max(48.0, bounds.height() - sub_h - pill_h * 0.45);
  const qreal diameter = std::max(44.0, std::min(bounds.width() - 12.0, avail_h));
  const qreal stroke = std::clamp(diameter * 0.11, 6.0, 12.0);

  const QPointF center(bounds.center().x(), bounds.top() + diameter * 0.5 + 2.0);
  const QRectF arc_rect(center.x() - diameter * 0.5 + stroke * 0.5,
                        center.y() - diameter * 0.5 + stroke * 0.5, diameter - stroke, diameter - stroke);

  // 270-degree arc: starts at 225 deg (bottom-left), sweeps clockwise -270 deg.
  constexpr int kStartAngle = 225 * 16;
  constexpr int kFullSpan = -270 * 16;

  // Background track arc.
  QColor track_color = c.border;
  track_color.setAlpha(c.light ? 170 : 210);
  QPen track_pen(track_color, stroke, Qt::SolidLine, Qt::RoundCap);
  p.setPen(track_pen);
  p.setBrush(Qt::NoBrush);
  p.drawArc(arc_rect, kStartAngle, kFullSpan);

  // Value arc.
  QColor arc_color = c.accent;
  if (!unknown_) {
    if (value_ >= 90.0) {
      arc_color = c.error;
    } else if (value_ >= 75.0) {
      arc_color = c.warn;
    } else if (!accent_override_.isValid()) {
      arc_color = (provenance_ == Provenance::Estimated) ? c.estimated : c.info;
    }

    const int span = static_cast<int>(std::lround(kFullSpan * (value_ / 100.0)));
    if (span != 0) {
      // Subtle glow ring under active arc.
      QColor halo = arc_color;
      halo.setAlpha(45);
      p.setPen(QPen(halo, stroke + 4.0, Qt::SolidLine, Qt::RoundCap));
      p.drawArc(arc_rect, kStartAngle, span);

      p.setPen(QPen(arc_color, stroke, Qt::SolidLine, Qt::RoundCap));
      p.drawArc(arc_rect, kStartAngle, span);
    }
  } else {
    QColor dash_color = c.muted;
    dash_color.setAlpha(110);
    p.setPen(QPen(dash_color, 1.5, Qt::DashLine, Qt::RoundCap));
    p.drawArc(arc_rect, kStartAngle, kFullSpan);
  }

  // Center value text.
  const QString main_text =
      unknown_ ? QStringLiteral("n/a")
               : (value_text_.isEmpty()
                      ? QStringLiteral("%1%").arg(static_cast<int>(std::lround(value_)))
                      : value_text_);
  QFont val_font = font();
  val_font.setBold(true);
  val_font.setPointSizeF(std::clamp(diameter * 0.17, 11.0, 20.0));
  p.setFont(val_font);
  p.setPen(unknown_ ? c.muted : c.text);
  const QRectF val_rect(arc_rect.left() + stroke, center.y() - diameter * 0.22,
                        arc_rect.width() - stroke * 2.0, diameter * 0.30);
  p.drawText(val_rect, Qt::AlignCenter, main_text);

  // Center caption label below value.
  if (!label_.isEmpty()) {
    QFont cap_font = font();
    cap_font.setBold(true);
    cap_font.setPointSizeF(std::clamp(diameter * 0.085, 8.0, 10.5));
    p.setFont(cap_font);
    p.setPen(c.muted);
    const QRectF lbl_rect(arc_rect.left() + stroke * 0.5, center.y() + diameter * 0.07,
                          arc_rect.width() - stroke, diameter * 0.20);
    const QString elided = QFontMetricsF(cap_font).elidedText(label_, Qt::ElideRight, lbl_rect.width());
    p.drawText(lbl_rect, Qt::AlignCenter, elided);
  }

  // Provenance pill nestled in the bottom opening of the 270-degree ring.
  const qreal pill_y = center.y() + diameter * 0.40;
  draw_provenance_pill(p, QPointF(center.x(), pill_y), provenance_, c);

  // Sublabel below the gauge.
  if (!sublabel_.isEmpty()) {
    QFont sub_font = font();
    sub_font.setPointSizeF(std::max(8.0, font().pointSizeF() * 0.85));
    p.setFont(sub_font);
    p.setPen(c.muted);
    const QRectF sub_rect(bounds.left(), bounds.bottom() - sub_h, bounds.width(), sub_h);
    const QString elided = QFontMetricsF(sub_font).elidedText(sublabel_, Qt::ElideRight, sub_rect.width());
    p.drawText(sub_rect, Qt::AlignHCenter | Qt::AlignVCenter, elided);
  }
}

// ============================================================================ MirroredThroughputWidget

MirroredThroughputWidget::MirroredThroughputWidget(QWidget* parent) : QWidget(parent) {
  setMouseTracking(true);
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
  setMinimumHeight(180);
}

void MirroredThroughputWidget::set_data(const std::vector<AgentThroughput>& rows) {
  rows_ = rows;
  if (hovered_index_ >= static_cast<int>(rows_.size())) {
    hovered_index_ = -1;
  }
  update();
}

void MirroredThroughputWidget::set_window_label(const QString& window) {
  window_label_ = window.isEmpty() ? QStringLiteral("24h") : window;
  update();
}

void MirroredThroughputWidget::set_selected_agent(const QString& agent_id) {
  selected_agent_ = agent_id;
  update();
}

void MirroredThroughputWidget::set_accent_color(const QColor& color) {
  accent_override_ = color;
  update();
}

QSize MirroredThroughputWidget::sizeHint() const { return {420, 210}; }
QSize MirroredThroughputWidget::minimumSizeHint() const { return {260, 170}; }

QRectF MirroredThroughputWidget::plot_rect() const {
  return QRectF(rect()).adjusted(14.0, 38.0, -14.0, -28.0);
}

int MirroredThroughputWidget::hit_test_column(const QPoint& pos) const {
  if (rows_.empty()) return -1;
  const QRectF plot = plot_rect();
  if (!plot.contains(pos)) return -1;
  const qreal col_w = plot.width() / static_cast<qreal>(rows_.size());
  if (col_w <= 0.0) return -1;
  const int idx = static_cast<int>((pos.x() - plot.left()) / col_w);
  if (idx < 0 || idx >= static_cast<int>(rows_.size())) return -1;
  return idx;
}

void MirroredThroughputWidget::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);

  const ChartColors c = resolve_colors(this, accent_override_);
  const QRectF outer = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);
  p.setPen(QPen(c.border, 1.0));
  p.setBrush(c.surface);
  p.drawRoundedRect(outer, 8.0, 8.0);

  // Header: title + window + legend pills.
  QFont title_font = font();
  title_font.setBold(true);
  p.setFont(title_font);
  p.setPen(c.text);
  p.drawText(QRectF(14.0, 8.0, outer.width() * 0.45, 22.0), Qt::AlignVCenter | Qt::AlignLeft,
             QStringLiteral("Agent Throughput (%1)").arg(window_label_));

  // Legend badges on right.
  qreal rx = outer.right() - 12.0;
  draw_badge_right(p, rx, 19.0, QStringLiteral("Lines · ESTIMATED"), c.estimated,
                   provenance_bg(Provenance::Estimated, c));
  rx -= QFontMetricsF(p.font()).horizontalAdvance(QStringLiteral("Lines · ESTIMATED")) + 22.0;
  draw_badge_right(p, rx, 19.0, QStringLiteral("Calls · MEASURED"), c.info,
                   provenance_bg(Provenance::Measured, c));

  const QRectF plot = plot_rect();
  const qreal mid_y = plot.center().y();

  if (rows_.empty()) {
    p.setFont(font());
    p.setPen(c.muted);
    p.drawText(plot, Qt::AlignCenter, QStringLiteral("No agent throughput data in this window."));
    return;
  }

  int64_t max_calls = 0;
  int64_t max_lines = 0;
  for (const auto& r : rows_) {
    max_calls = std::max(max_calls, std::max<int64_t>(0, r.provider_calls));
    max_lines = std::max(max_lines, std::max<int64_t>(0, r.lines_written));
  }

  // Zero baseline and subtle guide lines.
  QColor guide = c.border;
  guide.setAlpha(140);
  p.setPen(QPen(guide, 1.0, Qt::DashLine));
  p.drawLine(QPointF(plot.left(), plot.top() + plot.height() * 0.15),
             QPointF(plot.right(), plot.top() + plot.height() * 0.15));
  p.drawLine(QPointF(plot.left(), plot.bottom() - plot.height() * 0.15),
             QPointF(plot.right(), plot.bottom() - plot.height() * 0.15));

  p.setPen(QPen(c.border, 1.2));
  p.drawLine(QPointF(plot.left(), mid_y), QPointF(plot.right(), mid_y));

  const qreal half_h = std::max(8.0, (plot.height() * 0.5) - 6.0);
  const qreal col_w = plot.width() / static_cast<qreal>(rows_.size());
  const qreal bar_w = std::clamp(col_w * 0.46, 8.0, 34.0);

  QFont lbl_font = font();
  lbl_font.setPointSizeF(std::max(8.0, font().pointSizeF() * 0.85));
  const QFontMetricsF fm(lbl_font);

  for (size_t i = 0; i < rows_.size(); ++i) {
    const auto& r = rows_[i];
    const qreal cx = plot.left() + col_w * (static_cast<qreal>(i) + 0.5);
    const bool is_hover = (static_cast<int>(i) == hovered_index_);
    const bool is_sel = (!selected_agent_.isEmpty() && r.agent_id == selected_agent_);

    if (is_hover || is_sel) {
      QColor hl = c.accent;
      hl.setAlpha(is_sel ? 38 : 22);
      p.setPen(Qt::NoPen);
      p.setBrush(hl);
      p.drawRoundedRect(QRectF(cx - col_w * 0.44, plot.top(), col_w * 0.88, plot.height()), 5.0, 5.0);
    }

    // Upward bar: provider_calls (MEASURED).
    const qreal up_ratio =
        max_calls > 0 ? static_cast<qreal>(std::max<int64_t>(0, r.provider_calls)) / max_calls : 0.0;
    const qreal up_h = up_ratio > 0.0 ? std::max(3.0, up_ratio * half_h) : 0.0;
    if (up_h > 0.0) {
      const QColor up_color = r.accent.isValid() ? r.accent : c.info;
      p.setPen(Qt::NoPen);
      p.setBrush(up_color);
      p.drawRoundedRect(QRectF(cx - bar_w * 0.5, mid_y - up_h - 1.5, bar_w, up_h), 3.0, 3.0);
    }

    // Downward bar: lines_written (ESTIMATED).
    const qreal dn_ratio =
        max_lines > 0 ? static_cast<qreal>(std::max<int64_t>(0, r.lines_written)) / max_lines : 0.0;
    const qreal dn_h = dn_ratio > 0.0 ? std::max(3.0, dn_ratio * half_h) : 0.0;
    if (dn_h > 0.0) {
      p.setPen(Qt::NoPen);
      p.setBrush(c.estimated);
      p.drawRoundedRect(QRectF(cx - bar_w * 0.5, mid_y + 1.5, bar_w, dn_h), 3.0, 3.0);
    }

    // Agent label at bottom.
    p.setFont(lbl_font);
    p.setPen(is_sel ? c.text : c.muted);
    const QString name = r.display_name.isEmpty() ? r.agent_id : r.display_name;
    const QString elided = fm.elidedText(name, Qt::ElideRight, std::max(24.0, col_w - 4.0));
    p.drawText(QRectF(cx - col_w * 0.5, plot.bottom() + 4.0, col_w, 20.0), Qt::AlignCenter, elided);
  }
}

void MirroredThroughputWidget::mousePressEvent(QMouseEvent* event) {
  const int idx = hit_test_column(event->position().toPoint());
  if (idx >= 0 && idx < static_cast<int>(rows_.size())) {
    const QString id = rows_[static_cast<size_t>(idx)].agent_id;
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

void MirroredThroughputWidget::mouseMoveEvent(QMouseEvent* event) {
  const int idx = hit_test_column(event->position().toPoint());
  if (idx != hovered_index_) {
    hovered_index_ = idx;
    update();
  }
  if (idx >= 0 && idx < static_cast<int>(rows_.size())) {
    const auto& r = rows_[static_cast<size_t>(idx)];
    const QString name = r.display_name.isEmpty() ? r.agent_id : r.display_name;
    const QString tip =
        QStringLiteral("%1\nProvider calls: %2 (MEASURED)\nLines / events: %3 (ESTIMATED)\nLeft-click: inspect · Right-click: filter")
            .arg(name, format_compact_int(r.provider_calls), format_compact_int(r.lines_written));
    QToolTip::showText(event->globalPosition().toPoint(), tip, this);
  } else {
    QToolTip::hideText();
  }
}

void MirroredThroughputWidget::leaveEvent(QEvent*) {
  if (hovered_index_ != -1) {
    hovered_index_ = -1;
    update();
  }
}


}  // namespace rp::dashboard::ui
