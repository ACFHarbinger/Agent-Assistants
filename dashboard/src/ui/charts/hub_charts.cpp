#include "ui/charts/hub_charts.hpp"

#include <QEvent>
#include <QFont>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPen>
#include <QPushButton>
#include <QStyle>
#include <QTimer>
#include <QToolTip>
#include <QVBoxLayout>
#include <QVariant>

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>

#include "core/theme.hpp"

namespace rp::dashboard::ui {

namespace {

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

ChartColors resolve_colors(const QWidget* widget, const QColor& accent_override) {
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

QColor provenance_fg(Provenance p, const ChartColors& c) {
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

QColor provenance_bg(Provenance p, const ChartColors& c) {
  QColor base = provenance_fg(p, c);
  base.setAlpha(c.light ? 36 : 48);
  return base;
}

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

void draw_badge_right(QPainter& painter, qreal right_x, qreal center_y, const QString& text,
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

QColor status_event_color(const QString& status, const ChartColors& colors) {
  const QString lower = status.toLower();
  if (lower.contains(QStringLiteral("fail")) || lower.contains(QStringLiteral("error"))) {
    return colors.error;
  }
  if (lower.contains(QStringLiteral("pause")) || lower.contains(QStringLiteral("pend")) ||
      lower.contains(QStringLiteral("wait")) || lower.contains(QStringLiteral("wake"))) {
    return colors.warn;
  }
  if (lower.contains(QStringLiteral("complet")) || lower.contains(QStringLiteral("done")) ||
      lower == QStringLiteral("ok") || lower.contains(QStringLiteral("approv"))) {
    return colors.ok;
  }
  return colors.info;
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

bool is_valid_window(const QString& w) {
  return w == QStringLiteral("1h") || w == QStringLiteral("24h") || w == QStringLiteral("7d") ||
         w == QStringLiteral("30d") || w == QStringLiteral("all");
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

// ============================================================================ ActivityScrubberWidget

class ActivityScrubberWidget::TrackCanvas : public QWidget {
 public:
  explicit TrackCanvas(QWidget* parent, std::function<void(int)> on_pick)
      : QWidget(parent), on_pick_(std::move(on_pick)) {
    setMouseTracking(true);
    setMinimumHeight(44);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  }

  void set_state(const std::vector<ScrubberEvent>* events, int cursor, const QColor& accent) {
    events_ = events;
    cursor_ = cursor;
    accent_ = accent;
    update();
  }

  QSize sizeHint() const override { return {420, 46}; }

 protected:
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const ChartColors c = resolve_colors(this, accent_);
    const QRectF r = QRectF(rect()).adjusted(14.0, 6.0, -14.0, -6.0);
    const qreal mid_y = r.center().y();

    // Base track bar.
    p.setPen(Qt::NoPen);
    QColor track_bg = c.border;
    track_bg.setAlpha(180);
    p.setBrush(track_bg);
    p.drawRoundedRect(QRectF(r.left(), mid_y - 3.0, r.width(), 6.0), 3.0, 3.0);

    // Subtle quarter ticks.
    p.setPen(QPen(c.muted, 1.0));
    for (int i = 0; i <= 4; ++i) {
      const qreal tx = r.left() + r.width() * (static_cast<qreal>(i) / 4.0);
      p.drawLine(QPointF(tx, mid_y + 6.0), QPointF(tx, mid_y + 11.0));
    }

    if (!events_ || events_->empty()) {
      p.setPen(c.muted);
      p.drawText(r, Qt::AlignCenter, QStringLiteral("No timeline events in this window"));
      return;
    }

    // Active progress fill up to cursor.
    if (cursor_ >= 0 && cursor_ < static_cast<int>(events_->size())) {
      const qreal pos = std::clamp((*events_)[static_cast<size_t>(cursor_)].normalized_pos, 0.0, 1.0);
      p.setPen(Qt::NoPen);
      p.setBrush(c.accent);
      p.drawRoundedRect(QRectF(r.left(), mid_y - 3.0, r.width() * pos, 6.0), 3.0, 3.0);
    }

    // Event ticks.
    for (size_t i = 0; i < events_->size(); ++i) {
      const auto& ev = (*events_)[i];
      const qreal pos = std::clamp(ev.normalized_pos, 0.0, 1.0);
      const qreal x = r.left() + r.width() * pos;
      const QColor ev_col = status_event_color(ev.status, c);
      const bool active = (static_cast<int>(i) == cursor_);

      if (active) {
        QColor halo = ev_col;
        halo.setAlpha(70);
        p.setPen(Qt::NoPen);
        p.setBrush(halo);
        p.drawEllipse(QPointF(x, mid_y), 10.0, 10.0);

        p.setPen(QPen(c.text, 1.8));
        p.setBrush(ev_col);
        p.drawEllipse(QPointF(x, mid_y), 5.5, 5.5);
      } else {
        p.setPen(Qt::NoPen);
        p.setBrush(ev_col);
        p.drawRoundedRect(QRectF(x - 2.0, mid_y - 8.0, 4.0, 16.0), 2.0, 2.0);
      }
    }
  }

  void mousePressEvent(QMouseEvent* event) override {
    if (event->button() == Qt::LeftButton) {
      dragging_ = true;
      pick_at(event->position().x());
      event->accept();
      return;
    }
    QWidget::mousePressEvent(event);
  }

  void mouseMoveEvent(QMouseEvent* event) override {
    if (dragging_) {
      pick_at(event->position().x());
      event->accept();
      return;
    }
    const int idx = nearest_index(event->position().x());
    if (idx >= 0 && events_ && idx < static_cast<int>(events_->size())) {
      const auto& ev = (*events_)[static_cast<size_t>(idx)];
      QToolTip::showText(
          event->globalPosition().toPoint(),
          QStringLiteral("%1 · %2 [%3]\n%4").arg(ev.actor, ev.label, ev.status, ev.timestamp_text),
          this);
    }
  }

  void mouseReleaseEvent(QMouseEvent* event) override {
    dragging_ = false;
    QWidget::mouseReleaseEvent(event);
  }

 private:
  int nearest_index(qreal x) const {
    if (!events_ || events_->empty()) return -1;
    const QRectF r = QRectF(rect()).adjusted(14.0, 6.0, -14.0, -6.0);
    if (r.width() <= 0.0) return 0;
    const double target = std::clamp((x - r.left()) / r.width(), 0.0, 1.0);
    int best = 0;
    double best_dist = 2.0;
    for (size_t i = 0; i < events_->size(); ++i) {
      const double pos = std::clamp((*events_)[i].normalized_pos, 0.0, 1.0);
      const double dist = std::abs(pos - target);
      if (dist < best_dist) {
        best_dist = dist;
        best = static_cast<int>(i);
      }
    }
    return best;
  }

  void pick_at(qreal x) {
    const int idx = nearest_index(x);
    if (idx >= 0 && on_pick_) on_pick_(idx);
  }

  const std::vector<ScrubberEvent>* events_ = nullptr;
  int cursor_ = -1;
  QColor accent_;
  bool dragging_ = false;
  std::function<void(int)> on_pick_;
};

ActivityScrubberWidget::ActivityScrubberWidget(QWidget* parent) : QWidget(parent) {
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(10, 8, 10, 8);
  layout->setSpacing(6);

  auto* top = new QHBoxLayout();
  top->setSpacing(6);
  auto* title = new QLabel(QStringLiteral("Activity Timeline Replay"), this);
  QFont tf = title->font();
  tf.setBold(true);
  title->setFont(tf);
  top->addWidget(title);

  provenance_badge_ = new QLabel(provenance_label(Provenance::Unknown), this);
  provenance_badge_->setObjectName(QStringLiteral("scrubberProvenanceBadge"));
  provenance_badge_->setProperty("provenance", provenance_property_value(Provenance::Unknown));
  top->addWidget(provenance_badge_);
  top->addStretch(1);

  for (const QString& win : {QStringLiteral("1h"), QStringLiteral("24h"), QStringLiteral("7d"),
                             QStringLiteral("30d"), QStringLiteral("all")}) {
    auto* btn = new QPushButton(win, this);
    btn->setObjectName(QStringLiteral("scrubberWin_") + win);
    btn->setCheckable(true);
    btn->setAutoExclusive(false);
    connect(btn, &QPushButton::clicked, this, [this, win] { set_window(win); });
    top->addWidget(btn);
    window_buttons_[win] = btn;
  }
  layout->addLayout(top);

  track_ = new TrackCanvas(this, [this](int idx) {
    set_playing(false);
    set_cursor(idx);
  });
  track_->setObjectName(QStringLiteral("scrubberTrack"));
  layout->addWidget(track_);

  auto* controls = new QHBoxLayout();
  controls->setSpacing(6);
  step_back_btn_ = new QPushButton(QStringLiteral("|<"), this);
  step_back_btn_->setObjectName(QStringLiteral("scrubberStepBack"));
  step_back_btn_->setToolTip(QStringLiteral("Previous event"));
  connect(step_back_btn_, &QPushButton::clicked, this, &ActivityScrubberWidget::step_backward);

  play_btn_ = new QPushButton(QStringLiteral("Play"), this);
  play_btn_->setObjectName(QStringLiteral("scrubberPlay"));
  connect(play_btn_, &QPushButton::clicked, this, [this] { set_playing(!playing_); });

  step_fwd_btn_ = new QPushButton(QStringLiteral(">|"), this);
  step_fwd_btn_->setObjectName(QStringLiteral("scrubberStepForward"));
  step_fwd_btn_->setToolTip(QStringLiteral("Next event"));
  connect(step_fwd_btn_, &QPushButton::clicked, this, &ActivityScrubberWidget::step_forward);

  readout_label_ = new QLabel(QStringLiteral("No events in this window."), this);
  readout_label_->setObjectName(QStringLiteral("scrubberReadout"));
  readout_label_->setWordWrap(false);

  controls->addWidget(step_back_btn_);
  controls->addWidget(play_btn_);
  controls->addWidget(step_fwd_btn_);
  controls->addWidget(readout_label_, 1);
  layout->addLayout(controls);

  play_timer_ = new QTimer(this);
  play_timer_->setObjectName(QStringLiteral("scrubberReplayTimer"));
  play_timer_->setInterval(900);
  connect(play_timer_, &QTimer::timeout, this, &ActivityScrubberWidget::on_playback_tick);

  update_window_buttons();
  update_controls();
}

void ActivityScrubberWidget::set_events(const std::vector<ScrubberEvent>& events) {
  set_playing(false);
  events_ = events;
  if (events_.empty()) {
    cursor_ = -1;
  } else if (cursor_ < 0 || cursor_ >= static_cast<int>(events_.size())) {
    cursor_ = static_cast<int>(events_.size()) - 1;
  }
  update_controls();
}

void ActivityScrubberWidget::set_window(const QString& window_id) {
  const QString next = is_valid_window(window_id) ? window_id : QStringLiteral("24h");
  const bool changed = (next != current_window_);
  current_window_ = next;
  update_window_buttons();
  if (changed) {
    emit window_changed(current_window_);
  }
}

void ActivityScrubberWidget::set_cursor(int index) {
  if (events_.empty()) {
    if (cursor_ != -1) {
      cursor_ = -1;
      update_controls();
      emit cursor_changed(cursor_);
    }
    return;
  }
  const int clamped = std::clamp(index, 0, static_cast<int>(events_.size()) - 1);
  if (clamped != cursor_) {
    cursor_ = clamped;
    update_controls();
    emit cursor_changed(cursor_);
  }
}

void ActivityScrubberWidget::set_playing(bool playing) {
  if (playing && events_.empty()) {
    playing = false;
  }
  playing_ = playing;
  if (playing_) {
    if (cursor_ < 0 || cursor_ >= static_cast<int>(events_.size()) - 1) {
      set_cursor(0);
    }
    play_timer_->start();
  } else {
    play_timer_->stop();
  }
  update_controls();
}

void ActivityScrubberWidget::set_accent_color(const QColor& color) {
  accent_override_ = color;
  track_->set_state(&events_, cursor_, accent_override_);
}

void ActivityScrubberWidget::step_forward() {
  set_playing(false);
  if (events_.empty()) return;
  set_cursor(cursor_ + 1);
}

void ActivityScrubberWidget::step_backward() {
  set_playing(false);
  if (events_.empty()) return;
  set_cursor(cursor_ <= 0 ? 0 : cursor_ - 1);
}

QPushButton* ActivityScrubberWidget::window_button(const QString& window_id) const {
  const auto it = window_buttons_.find(window_id);
  return it != window_buttons_.end() ? it->second : nullptr;
}

QSize ActivityScrubberWidget::sizeHint() const { return {520, 128}; }
QSize ActivityScrubberWidget::minimumSizeHint() const { return {320, 118}; }

void ActivityScrubberWidget::update_window_buttons() {
  for (const auto& [win, btn] : window_buttons_) {
    const bool active = (win == current_window_);
    btn->setChecked(active);
    btn->setProperty("role", active ? QStringLiteral("primary") : QStringLiteral("ghost"));
    if (btn->style()) {
      btn->style()->unpolish(btn);
      btn->style()->polish(btn);
    }
  }
}

void ActivityScrubberWidget::update_controls() {
  const bool has = !events_.empty();
  step_back_btn_->setEnabled(has && cursor_ > 0);
  step_fwd_btn_->setEnabled(has && cursor_ + 1 < static_cast<int>(events_.size()));
  play_btn_->setEnabled(has);
  play_btn_->setText(playing_ ? QStringLiteral("Pause") : QStringLiteral("Play"));

  Provenance prov = Provenance::Unknown;
  if (has && cursor_ >= 0 && cursor_ < static_cast<int>(events_.size())) {
    const auto& ev = events_[static_cast<size_t>(cursor_)];
    prov = ev.provenance;
    QString line = QStringLiteral("[%1/%2] ").arg(cursor_ + 1).arg(events_.size());
    if (!ev.actor.isEmpty()) line += ev.actor + QStringLiteral(" · ");
    line += ev.label;
    if (!ev.status.isEmpty()) line += QStringLiteral(" [") + ev.status + QStringLiteral("]");
    if (!ev.timestamp_text.isEmpty()) line += QStringLiteral(" · ") + ev.timestamp_text;
    readout_label_->setText(line);
  } else {
    readout_label_->setText(QStringLiteral("No events in %1 window.").arg(current_window_));
  }

  provenance_badge_->setText(provenance_label(prov));
  provenance_badge_->setProperty("provenance", provenance_property_value(prov));
  if (provenance_badge_->style()) {
    provenance_badge_->style()->unpolish(provenance_badge_);
    provenance_badge_->style()->polish(provenance_badge_);
  }

  track_->set_state(&events_, cursor_, accent_override_);
}

void ActivityScrubberWidget::on_playback_tick() {
  if (!playing_ || events_.empty()) {
    set_playing(false);
    return;
  }
  if (cursor_ + 1 >= static_cast<int>(events_.size())) {
    set_playing(false);
    return;
  }
  set_cursor(cursor_ + 1);
}

}  // namespace rp::dashboard::ui
