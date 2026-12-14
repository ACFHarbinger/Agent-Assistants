#include "ui/charts/hub_charts.hpp"

#include <QEvent>
#include <QFont>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPushButton>
#include <QShowEvent>
#include <QStyle>
#include <QTimer>
#include <QToolTip>
#include <QVBoxLayout>
#include <QVariant>

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <unordered_map>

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
  if (playing && (events_.empty() || reduced_motion_)) {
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

void ActivityScrubberWidget::set_reduced_motion(bool reduced) {
  if (reduced_motion_ == reduced) return;
  reduced_motion_ = reduced;
  if (reduced_motion_ && playing_) {
    set_playing(false);
  } else {
    update_controls();
  }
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
  play_btn_->setEnabled(has && !reduced_motion_);
  play_btn_->setText(playing_ ? QStringLiteral("Pause") : QStringLiteral("Play"));
  play_btn_->setToolTip(reduced_motion_ ? QStringLiteral("Auto-replay paused (reduced motion enabled)")
                                        : QStringLiteral("Replay events in this window"));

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

// ============================================================================ OrionConstellationWidget

namespace {

Qt::PenStyle provenance_pen_style(Provenance p) {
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

QString agent_initials(const QString& name) {
  const QString trimmed = name.trimmed();
  if (trimmed.isEmpty()) return QStringLiteral("?");
  const QStringList parts = trimmed.split(QChar(' '), Qt::SkipEmptyParts);
  if (parts.size() >= 2) {
    return (parts[0].left(1) + parts[1].left(1)).toUpper();
  }
  return trimmed.left(2).toUpper();
}

QPointF quad_point(const QPointF& p0, const QPointF& ctrl, const QPointF& p1, qreal t) {
  const qreal u = 1.0 - t;
  return u * u * p0 + 2.0 * u * t * ctrl + t * t * p1;
}

QPointF edge_control_point(const QPointF& a, const QPointF& b, int index_offset) {
  const QPointF mid = (a + b) * 0.5;
  const QPointF d = b - a;
  const qreal len = std::hypot(d.x(), d.y());
  if (len < 1e-3) return mid;
  const QPointF perp(-d.y() / len, d.x() / len);
  const qreal bend = std::clamp(len * 0.16, 14.0, 38.0) * (index_offset % 2 == 0 ? 1.0 : -1.0);
  return mid + perp * bend;
}

qreal dist_to_quad(const QPointF& pt, const QPointF& p0, const QPointF& ctrl, const QPointF& p1) {
  qreal best = 1e9;
  constexpr int kSamples = 16;
  for (int i = 0; i <= kSamples; ++i) {
    const QPointF q = quad_point(p0, ctrl, p1, static_cast<qreal>(i) / kSamples);
    const qreal d = std::hypot(pt.x() - q.x(), pt.y() - q.y());
    if (d < best) best = d;
  }
  return best;
}

QColor agent_palette_color(size_t idx, const ChartColors& c) {
  static const std::array<const char*, 6> kDarkSwatches = {
      "#58a6ff", "#a855f7", "#3fb950", "#f59e0b", "#38bdf8", "#f472b6",
  };
  static const std::array<const char*, 6> kLightSwatches = {
      "#1d4ed8", "#7c3aed", "#15803d", "#b45309", "#0369a1", "#be185d",
  };
  return QColor(QString::fromLatin1(c.light ? kLightSwatches[idx % kLightSwatches.size()]
                                            : kDarkSwatches[idx % kDarkSwatches.size()]));
}

}  // namespace

OrionConstellationWidget::OrionConstellationWidget(QWidget* parent) : QWidget(parent) {
  setMouseTracking(true);
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
  setProperty("provenance", provenance_property_value(Provenance::Unknown));

  pulse_timer_ = new QTimer(this);
  pulse_timer_->setObjectName(QStringLiteral("orionPulseTimer"));
  pulse_timer_->setInterval(80);
  connect(pulse_timer_, &QTimer::timeout, this, [this] {
    if (reduced_motion_ || stuck_count() == 0 || !isVisible()) {
      pulse_timer_->stop();
      return;
    }
    pulse_phase_ = std::fmod(pulse_phase_ + 0.14, 6.2831853);
    update();
  });
}

void OrionConstellationWidget::set_graph(const std::vector<OrionNode>& nodes,
                                         const std::vector<OrionEdge>& edges) {
  nodes_ = nodes;
  edges_ = edges;
  hovered_node_ = -1;
  hovered_edge_ = -1;
  setProperty("provenance", provenance_property_value(aggregate_provenance()));
  sync_pulse_timer();
  update();
}

void OrionConstellationWidget::set_window_label(const QString& window) {
  window_label_ = is_valid_window(window) ? window : QStringLiteral("24h");
  update();
}

void OrionConstellationWidget::set_selected_agent(const QString& agent_id) {
  if (selected_agent_ != agent_id) {
    selected_agent_ = agent_id;
    update();
  }
}

void OrionConstellationWidget::set_accent_color(const QColor& color) {
  accent_override_ = color;
  update();
}

void OrionConstellationWidget::set_reduced_motion(bool reduced) {
  if (reduced_motion_ == reduced) return;
  reduced_motion_ = reduced;
  if (reduced_motion_) {
    pulse_phase_ = 0.0;
  }
  sync_pulse_timer();
  update();
}

int OrionConstellationWidget::stuck_count() const {
  int count = 0;
  for (const auto& n : nodes_) {
    if (n.stuck) ++count;
  }
  for (const auto& e : edges_) {
    if (e.stuck) ++count;
  }
  return count;
}

QPointF OrionConstellationWidget::node_center_for_test(const QString& agent_id) const {
  const auto layout = compute_layout();
  for (size_t i = 0; i < nodes_.size() && i < layout.size(); ++i) {
    if (nodes_[i].agent_id == agent_id) return layout[i].center;
  }
  return {};
}

QSize OrionConstellationWidget::sizeHint() const { return {460, 260}; }
QSize OrionConstellationWidget::minimumSizeHint() const { return {300, 210}; }

QRectF OrionConstellationWidget::canvas_rect() const {
  return QRectF(rect()).adjusted(14.0, 40.0, -14.0, -30.0);
}

Provenance OrionConstellationWidget::aggregate_provenance() const {
  bool any_measured = false;
  bool any_estimated = false;
  for (const auto& n : nodes_) {
    if (n.provenance == Provenance::Measured) any_measured = true;
    if (n.provenance == Provenance::Estimated) any_estimated = true;
  }
  for (const auto& e : edges_) {
    if (e.provenance == Provenance::Measured) any_measured = true;
    if (e.provenance == Provenance::Estimated) any_estimated = true;
  }
  if (any_measured && !any_estimated) return Provenance::Measured;
  if (any_estimated || any_measured) return Provenance::Estimated;
  return Provenance::Unknown;
}

void OrionConstellationWidget::sync_pulse_timer() {
  if (!pulse_timer_) return;
  if (!reduced_motion_ && isVisible() && stuck_count() > 0) {
    if (!pulse_timer_->isActive()) pulse_timer_->start();
  } else {
    if (pulse_timer_->isActive()) pulse_timer_->stop();
  }
}

std::vector<OrionConstellationWidget::NodeLayout> OrionConstellationWidget::compute_layout() const {
  std::vector<NodeLayout> out(nodes_.size());
  if (nodes_.empty()) return out;

  const QRectF c = canvas_rect();
  const QPointF center = c.center();
  int64_t max_w = 1;
  size_t hub_idx = 0;
  for (size_t i = 0; i < nodes_.size(); ++i) {
    if (nodes_[i].activity_weight > max_w) {
      max_w = nodes_[i].activity_weight;
      hub_idx = i;
    }
  }
  // Prefer an oversight/lead node as the constellation anchor if present.
  for (size_t i = 0; i < nodes_.size(); ++i) {
    const QString r = nodes_[i].role.toLower();
    if (r.contains(QStringLiteral("lead")) || r.contains(QStringLiteral("captain")) ||
        r.contains(QStringLiteral("mate"))) {
      hub_idx = i;
      break;
    }
  }

  const auto radius_for = [&](const OrionNode& n) -> qreal {
    const double ratio =
        max_w > 0 ? std::clamp(static_cast<double>(n.activity_weight) / static_cast<double>(max_w),
                               0.0, 1.0)
                  : 0.0;
    return 14.0 + ratio * 8.0;
  };

  if (nodes_.size() == 1) {
    out[0] = {center, radius_for(nodes_[0])};
    return out;
  }

  const qreal rx = std::max(54.0, c.width() * 0.37);
  const qreal ry = std::max(44.0, c.height() * 0.35);
  if (nodes_.size() >= 4) {
    out[hub_idx] = {center, radius_for(nodes_[hub_idx]) + 2.0};
    const size_t ring_n = nodes_.size() - 1;
    // Offset ring by 45 degrees when 4 outer nodes so edges run diagonally with
    // generous clearance from top/bottom node labels.
    const double start_angle = (ring_n == 4) ? -0.78539816 : -1.5707963;
    size_t k = 0;
    for (size_t i = 0; i < nodes_.size(); ++i) {
      if (i == hub_idx) continue;
      const double angle =
          start_angle + (6.2831853 * static_cast<double>(k)) / static_cast<double>(ring_n);
      out[i] = {QPointF(center.x() + rx * std::cos(angle), center.y() + ry * std::sin(angle)),
                radius_for(nodes_[i])};
      ++k;
    }
  } else {
    for (size_t i = 0; i < nodes_.size(); ++i) {
      const double angle = -1.5707963 + (6.2831853 * static_cast<double>(i)) /
                                            static_cast<double>(nodes_.size());
      out[i] = {QPointF(center.x() + rx * 0.85 * std::cos(angle),
                        center.y() + ry * 0.85 * std::sin(angle)),
                radius_for(nodes_[i])};
    }
  }
  return out;
}

int OrionConstellationWidget::hit_test_node(const QPointF& pos) const {
  const auto layout = compute_layout();
  for (size_t i = 0; i < layout.size(); ++i) {
    const qreal d = std::hypot(pos.x() - layout[i].center.x(), pos.y() - layout[i].center.y());
    if (d <= layout[i].radius + 6.0) return static_cast<int>(i);
  }
  return -1;
}

int OrionConstellationWidget::hit_test_edge(const QPointF& pos) const {
  if (edges_.empty() || nodes_.empty()) return -1;
  const auto layout = compute_layout();
  std::unordered_map<std::string, size_t> index_of;
  for (size_t i = 0; i < nodes_.size(); ++i) {
    index_of[nodes_[i].agent_id.toStdString()] = i;
  }
  int best_idx = -1;
  qreal best_dist = 10.0;
  for (size_t i = 0; i < edges_.size(); ++i) {
    const auto it_a = index_of.find(edges_[i].from_agent.toStdString());
    const auto it_b = index_of.find(edges_[i].to_agent.toStdString());
    if (it_a == index_of.end() || it_b == index_of.end() || it_a->second == it_b->second) continue;
    const QPointF a = layout[it_a->second].center;
    const QPointF b = layout[it_b->second].center;
    const QPointF ctrl = edge_control_point(a, b, static_cast<int>(i));
    const qreal d = dist_to_quad(pos, a, ctrl, b);
    if (d < best_dist) {
      best_dist = d;
      best_idx = static_cast<int>(i);
    }
  }
  return best_idx;
}

void OrionConstellationWidget::showEvent(QShowEvent* event) {
  QWidget::showEvent(event);
  sync_pulse_timer();
}

void OrionConstellationWidget::hideEvent(QHideEvent* event) {
  QWidget::hideEvent(event);
  if (pulse_timer_ && pulse_timer_->isActive()) pulse_timer_->stop();
}

void OrionConstellationWidget::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);

  const ChartColors c = resolve_colors(this, accent_override_);
  const QRectF card = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);
  p.setPen(QPen(c.border, 1.0));
  p.setBrush(c.surface);
  p.drawRoundedRect(card, 10.0, 10.0);

  // Header
  QFont title_f = font();
  title_f.setBold(true);
  p.setFont(title_f);
  p.setPen(c.text);
  p.drawText(QRectF(14.0, 8.0, card.width() - 210.0, 22.0), Qt::AlignLeft | Qt::AlignVCenter,
             QStringLiteral("Orion Constellation · %1").arg(window_label_));

  const Provenance agg = aggregate_provenance();
  draw_badge_right(p, card.right() - 12.0, 19.0, provenance_label(agg), provenance_fg(agg, c),
                   provenance_bg(agg, c));

  const int stuck = stuck_count();
  if (stuck > 0) {
    QColor sbg = c.error;
    sbg.setAlpha(c.light ? 34 : 52);
    draw_badge_right(p, card.right() - 104.0, 19.0, QStringLiteral("%1 stuck").arg(stuck), c.error,
                     sbg);
  }

  const QRectF area = canvas_rect();
  // Subtle constellation orbit guide.
  {
    QColor guide = c.border;
    guide.setAlpha(c.light ? 80 : 65);
    p.setPen(QPen(guide, 1.0, Qt::DotLine));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(area.center(), std::max(44.0, area.width() * 0.36),
                  std::max(34.0, area.height() * 0.34));
  }

  if (nodes_.empty()) {
    QFont mf = font();
    p.setFont(mf);
    p.setPen(c.muted);
    p.drawText(area, Qt::AlignCenter,
               QStringLiteral("No agents in %1 constellation yet.").arg(window_label_));
    return;
  }

  const auto layout = compute_layout();
  std::unordered_map<std::string, size_t> index_of;
  for (size_t i = 0; i < nodes_.size(); ++i) {
    index_of[nodes_[i].agent_id.toStdString()] = i;
  }

  const QString focus_agent =
      (hovered_node_ >= 0 && hovered_node_ < static_cast<int>(nodes_.size()))
          ? nodes_[static_cast<size_t>(hovered_node_)].agent_id
          : selected_agent_;

  // Edges
  for (size_t i = 0; i < edges_.size(); ++i) {
    const auto& edge = edges_[i];
    const auto it_a = index_of.find(edge.from_agent.toStdString());
    const auto it_b = index_of.find(edge.to_agent.toStdString());
    if (it_a == index_of.end() || it_b == index_of.end() || it_a->second == it_b->second) continue;

    const QPointF a = layout[it_a->second].center;
    const QPointF b = layout[it_b->second].center;
    const QPointF ctrl = edge_control_point(a, b, static_cast<int>(i));

    const bool hovered = (static_cast<int>(i) == hovered_edge_);
    const bool incident = !focus_agent.isEmpty() &&
                          (edge.from_agent == focus_agent || edge.to_agent == focus_agent);
    const bool dimmed = !focus_agent.isEmpty() && !incident && !hovered;

    QColor col = edge.stuck
                     ? c.error
                     : (edge.kind == QStringLiteral("wake")
                            ? c.warn
                            : provenance_fg(edge.provenance, c));
    if (dimmed) col.setAlpha(60);
    else if (!hovered && !incident && !edge.stuck) col.setAlpha(185);

    const qreal width = std::clamp(1.3 + std::log2(static_cast<double>(std::max<int64_t>(1, edge.count)) + 1.0) * 0.9,
                                   1.4, 4.4) +
                        (hovered ? 1.0 : 0.0);

    QPainterPath path;
    path.moveTo(a);
    path.quadTo(ctrl, b);
    p.setPen(QPen(col, width, provenance_pen_style(edge.provenance), Qt::RoundCap));
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);

    // Directional arrowhead near target node perimeter.
    const qreal r_target = layout[it_b->second].radius + 4.0;
    const QPointF tan = b - ctrl;
    const qreal tlen = std::hypot(tan.x(), tan.y());
    if (tlen > 1e-3) {
      const QPointF dir(tan.x() / tlen, tan.y() / tlen);
      const QPointF tip = b - dir * r_target;
      const QPointF perp(-dir.y(), dir.x());
      QPolygonF arrow;
      arrow << tip << (tip - dir * 7.5 + perp * 4.0) << (tip - dir * 7.5 - perp * 4.0);
      p.setPen(Qt::NoPen);
      p.setBrush(col);
      p.drawPolygon(arrow);
    }

    // Midpoint count / stuck pill.
    const QPointF mid = quad_point(a, ctrl, b, 0.5);
    if (!dimmed && (edge.count > 1 || edge.stuck || hovered)) {
      const QString badge =
          edge.stuck ? QStringLiteral("! %1").arg(edge.count) : QString::number(edge.count);
      QFont bf = font();
      bf.setBold(true);
      bf.setPointSizeF(std::max(7.0, bf.pointSizeF() * 0.76));
      p.setFont(bf);
      const QFontMetricsF fm(bf);
      const qreal bw = fm.horizontalAdvance(badge) + 8.0;
      const qreal bh = fm.height() + 2.0;
      const QRectF br(mid.x() - bw * 0.5, mid.y() - bh * 0.5, bw, bh);
      p.setPen(QPen(col, 1.0));
      p.setBrush(c.surface);
      p.drawRoundedRect(br, bh * 0.5, bh * 0.5);
      p.setPen(col);
      p.drawText(br, Qt::AlignCenter, badge);
    }
  }

  // Nodes
  for (size_t i = 0; i < nodes_.size(); ++i) {
    const auto& node = nodes_[i];
    const QPointF ctr = layout[i].center;
    const qreal r = layout[i].radius;
    const bool selected = (!selected_agent_.isEmpty() && node.agent_id == selected_agent_);
    const bool hovered = (static_cast<int>(i) == hovered_node_);

    const QColor base = node.accent.isValid() ? node.accent : agent_palette_color(i, c);
    const QColor prov_col = provenance_fg(node.provenance, c);

    // Stuck halo (static when reduced_motion_, gentle pulse when motion allowed).
    if (node.stuck) {
      const qreal pulse = reduced_motion_ ? 0.0 : (0.5 + 0.5 * std::sin(pulse_phase_)) * 4.5;
      QColor halo = c.error;
      halo.setAlpha(reduced_motion_ ? 72 : static_cast<int>(50 + 35 * std::sin(pulse_phase_)));
      p.setPen(QPen(c.error, 1.6));
      p.setBrush(halo);
      p.drawEllipse(ctr, r + 5.0 + pulse, r + 5.0 + pulse);
    }

    // Selection / hover glow
    if (selected || hovered) {
      QColor glow = c.accent;
      glow.setAlpha(52);
      p.setPen(QPen(c.accent, 2.0));
      p.setBrush(glow);
      p.drawEllipse(ctr, r + 4.0, r + 4.0);
    }

    // Outer provenance ring
    p.setPen(QPen(prov_col, 1.8, provenance_pen_style(node.provenance)));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(ctr, r + 1.5, r + 1.5);

    // Core disc
    QColor fill = base;
    fill.setAlpha(node.provenance == Provenance::Unknown ? 90 : 210);
    p.setPen(QPen(c.surface, 1.4));
    p.setBrush(fill);
    p.drawEllipse(ctr, r - 1.0, r - 1.0);

    // Initials inside node
    QFont inf = font();
    inf.setBold(true);
    inf.setPointSizeF(std::max(7.5, inf.pointSizeF() * 0.85));
    p.setFont(inf);
    p.setPen(c.light ? QColor(QStringLiteral("#ffffff")) : QColor(QStringLiteral("#0d1117")));
    p.drawText(QRectF(ctr.x() - r, ctr.y() - r, r * 2.0, r * 2.0), Qt::AlignCenter,
               agent_initials(node.display_name.isEmpty() ? node.agent_id : node.display_name));

    // Stuck exclamation badge on top-right of node
    if (node.stuck) {
      const QPointF bp(ctr.x() + r * 0.72, ctr.y() - r * 0.72);
      p.setPen(QPen(c.surface, 1.2));
      p.setBrush(c.error);
      p.drawEllipse(bp, 6.5, 6.5);
      p.setPen(QColor(QStringLiteral("#ffffff")));
      p.drawText(QRectF(bp.x() - 6.0, bp.y() - 6.0, 12.0, 12.0), Qt::AlignCenter,
                 QStringLiteral("!"));
    }

    // Label beneath node
    QFont lf = font();
    lf.setBold(selected || hovered || node.stuck);
    lf.setPointSizeF(std::max(7.5, lf.pointSizeF() * 0.84));
    p.setFont(lf);
    p.setPen(node.stuck ? c.error : (selected ? c.accent : c.text));
    const QString label = node.display_name.isEmpty() ? node.agent_id : node.display_name;
    p.drawText(QRectF(ctr.x() - 56.0, ctr.y() + r + 3.0, 112.0, 16.0),
               Qt::AlignHCenter | Qt::AlignTop, label);
  }

  // Footer legend
  QFont leg = font();
  leg.setPointSizeF(std::max(7.0, leg.pointSizeF() * 0.78));
  p.setFont(leg);
  p.setPen(c.muted);
  const QString motion_note =
      reduced_motion_ ? QStringLiteral(" · Reduced motion") : QString();
  p.drawText(QRectF(14.0, card.bottom() - 22.0, card.width() - 28.0, 16.0),
             Qt::AlignLeft | Qt::AlignVCenter,
             QStringLiteral("Solid: Measured · Dashed: Estimated · Dotted: Unknown · Left-click: "
                            "Timeline drawer%1")
                 .arg(motion_note));
}

void OrionConstellationWidget::mousePressEvent(QMouseEvent* event) {
  const int node_idx = hit_test_node(event->position());
  if (node_idx >= 0 && node_idx < static_cast<int>(nodes_.size())) {
    const auto& n = nodes_[static_cast<size_t>(node_idx)];
    if (event->button() == Qt::LeftButton) {
      set_selected_agent(n.agent_id);
      emit agent_clicked(n.agent_id);
      QString summary = QStringLiteral("Agent: %1 (%2)\nProvenance: %3\nActivity weight: %4")
                            .arg(n.display_name, n.agent_id, provenance_label(n.provenance))
                            .arg(n.activity_weight);
      if (!n.role.isEmpty()) summary += QStringLiteral("\nRole: %1").arg(n.role);
      if (n.stuck) {
        summary += QStringLiteral("\nStatus: STUCK — %1")
                       .arg(n.stuck_reason.isEmpty() ? QStringLiteral("Pending/failed work")
                                                     : n.stuck_reason);
      }
      emit timeline_drawer_requested(n.agent_id,
                                     n.display_name.isEmpty() ? n.agent_id : n.display_name,
                                     summary, n.provenance);
      event->accept();
      return;
    }
    if (event->button() == Qt::RightButton) {
      emit agent_filter_requested(n.agent_id);
      event->accept();
      return;
    }
  }

  const int edge_idx = hit_test_edge(event->position());
  if (edge_idx >= 0 && edge_idx < static_cast<int>(edges_.size()) &&
      event->button() == Qt::LeftButton) {
    const auto& e = edges_[static_cast<size_t>(edge_idx)];
    emit edge_clicked(e.from_agent, e.to_agent);
    QString summary = QStringLiteral("Handoff: %1 -> %2\nKind: %3 · Count: %4\nProvenance: %5")
                          .arg(e.from_agent, e.to_agent, e.kind)
                          .arg(e.count)
                          .arg(provenance_label(e.provenance));
    if (e.stuck) summary += QStringLiteral("\nState: STUCK / BLOCKED");
    if (!e.detail.isEmpty()) summary += QStringLiteral("\n%1").arg(e.detail);
    emit timeline_drawer_requested(
        e.from_agent, QStringLiteral("%1 -> %2").arg(e.from_agent, e.to_agent), summary,
        e.provenance);
    event->accept();
    return;
  }

  QWidget::mousePressEvent(event);
}

void OrionConstellationWidget::mouseMoveEvent(QMouseEvent* event) {
  const int node_idx = hit_test_node(event->position());
  const int edge_idx = (node_idx < 0) ? hit_test_edge(event->position()) : -1;
  if (node_idx != hovered_node_ || edge_idx != hovered_edge_) {
    hovered_node_ = node_idx;
    hovered_edge_ = edge_idx;
    setCursor((node_idx >= 0 || edge_idx >= 0) ? Qt::PointingHandCursor : Qt::ArrowCursor);
    update();
  }
  if (node_idx >= 0 && node_idx < static_cast<int>(nodes_.size())) {
    const auto& n = nodes_[static_cast<size_t>(node_idx)];
    QString tip = QStringLiteral("%1 [%2]\nActivity: %3")
                      .arg(n.display_name.isEmpty() ? n.agent_id : n.display_name,
                           provenance_label(n.provenance))
                      .arg(n.activity_weight);
    if (n.stuck) {
      tip += QStringLiteral("\nSTUCK: %1")
                 .arg(n.stuck_reason.isEmpty() ? QStringLiteral("Blocked work") : n.stuck_reason);
    }
    tip += QStringLiteral("\nLeft-click: Timeline drawer · Right-click: Filter Activity");
    QToolTip::showText(event->globalPosition().toPoint(), tip, this);
  } else if (edge_idx >= 0 && edge_idx < static_cast<int>(edges_.size())) {
    const auto& e = edges_[static_cast<size_t>(edge_idx)];
    QString tip = QStringLiteral("%1 -> %2 · %3 %4 [%5]")
                      .arg(e.from_agent, e.to_agent)
                      .arg(e.count)
                      .arg(e.kind, provenance_label(e.provenance));
    if (e.stuck) tip += QStringLiteral("\nSTUCK handoff");
    if (!e.detail.isEmpty()) tip += QStringLiteral("\n%1").arg(e.detail);
    QToolTip::showText(event->globalPosition().toPoint(), tip, this);
  }
}

void OrionConstellationWidget::leaveEvent(QEvent* event) {
  hovered_node_ = -1;
  hovered_edge_ = -1;
  setCursor(Qt::ArrowCursor);
  update();
  QWidget::leaveEvent(event);
}

// ============================================================================ HandoffRibbonWidget

HandoffRibbonWidget::HandoffRibbonWidget(QWidget* parent) : QWidget(parent) {
  setMouseTracking(true);
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
  setProperty("provenance", provenance_property_value(Provenance::Unknown));
}

void HandoffRibbonWidget::set_flows(const std::vector<HandoffFlow>& flows) {
  flows_ = flows;
  hovered_flow_ = -1;
  hovered_agent_.clear();
  setProperty("provenance", provenance_property_value(aggregate_provenance()));
  update();
}

void HandoffRibbonWidget::set_window_label(const QString& window) {
  window_label_ = is_valid_window(window) ? window : QStringLiteral("24h");
  update();
}

void HandoffRibbonWidget::set_selected_agent(const QString& agent_id) {
  if (selected_agent_ != agent_id) {
    selected_agent_ = agent_id;
    update();
  }
}

void HandoffRibbonWidget::set_accent_color(const QColor& color) {
  accent_override_ = color;
  update();
}

void HandoffRibbonWidget::set_reduced_motion(bool reduced) {
  if (reduced_motion_ != reduced) {
    reduced_motion_ = reduced;
    update();
  }
}

QSize HandoffRibbonWidget::sizeHint() const { return {460, 260}; }
QSize HandoffRibbonWidget::minimumSizeHint() const { return {300, 210}; }

QRectF HandoffRibbonWidget::plot_rect() const {
  return QRectF(rect()).adjusted(14.0, 42.0, -14.0, -28.0);
}

Provenance HandoffRibbonWidget::aggregate_provenance() const {
  bool any_measured = false;
  bool any_estimated = false;
  for (const auto& f : flows_) {
    if (f.provenance == Provenance::Measured) any_measured = true;
    if (f.provenance == Provenance::Estimated) any_estimated = true;
  }
  if (any_measured && !any_estimated) return Provenance::Measured;
  if (any_estimated || any_measured) return Provenance::Estimated;
  return Provenance::Unknown;
}

HandoffRibbonWidget::LayoutCache HandoffRibbonWidget::compute_layout() const {
  LayoutCache cache;
  if (flows_.empty()) return cache;

  const QRectF r = plot_rect();
  const qreal rail_w = 12.0;
  const qreal label_pad = std::min<qreal>(122.0, std::max<qreal>(76.0, r.width() * 0.24));
  const qreal left_x = r.left() + label_pad;
  const qreal right_x = r.right() - label_pad - rail_w;
  if (right_x <= left_x + 30.0) return cache;

  std::unordered_map<std::string, size_t> left_idx;
  std::unordered_map<std::string, size_t> right_idx;

  for (const auto& f : flows_) {
    const int64_t w = std::max<int64_t>(1, f.count);
    const std::string fk = f.from_agent.toStdString();
    auto it_l = left_idx.find(fk);
    if (it_l == left_idx.end()) {
      left_idx[fk] = cache.left_rails.size();
      cache.left_rails.push_back(
          {f.from_agent, f.from_label.isEmpty() ? f.from_agent : f.from_label, w, {}, f.stuck,
           f.provenance});
    } else {
      cache.left_rails[it_l->second].total += w;
      cache.left_rails[it_l->second].stuck = cache.left_rails[it_l->second].stuck || f.stuck;
    }

    const std::string tk = f.to_agent.toStdString();
    auto it_r = right_idx.find(tk);
    if (it_r == right_idx.end()) {
      right_idx[tk] = cache.right_rails.size();
      cache.right_rails.push_back(
          {f.to_agent, f.to_label.isEmpty() ? f.to_agent : f.to_label, w, {}, f.stuck,
           f.provenance});
    } else {
      cache.right_rails[it_r->second].total += w;
      cache.right_rails[it_r->second].stuck = cache.right_rails[it_r->second].stuck || f.stuck;
    }
  }

  auto place_rails = [&](std::vector<RailSlot>& rails, qreal x) {
    if (rails.empty()) return;
    int64_t sum = 0;
    for (const auto& s : rails) sum += std::max<int64_t>(1, s.total);
    const qreal gap = 8.0;
    const qreal avail_h = std::max(24.0, r.height() - gap * static_cast<qreal>(rails.size() - 1));
    qreal y = r.top();
    for (auto& s : rails) {
      const qreal h = std::max(14.0, avail_h * (static_cast<qreal>(s.total) / static_cast<qreal>(sum)));
      s.rect = QRectF(x, y, rail_w, h);
      y += h + gap;
    }
  };

  place_rails(cache.left_rails, left_x);
  place_rails(cache.right_rails, right_x);

  std::vector<qreal> left_cursor(cache.left_rails.size(), 0.0);
  std::vector<qreal> right_cursor(cache.right_rails.size(), 0.0);
  for (size_t i = 0; i < cache.left_rails.size(); ++i) left_cursor[i] = cache.left_rails[i].rect.top();
  for (size_t i = 0; i < cache.right_rails.size(); ++i) {
    right_cursor[i] = cache.right_rails[i].rect.top();
  }

  for (size_t i = 0; i < flows_.size(); ++i) {
    const auto& f = flows_[i];
    const size_t li = left_idx[f.from_agent.toStdString()];
    const size_t ri = right_idx[f.to_agent.toStdString()];
    const auto& ls = cache.left_rails[li];
    const auto& rs = cache.right_rails[ri];
    const int64_t w = std::max<int64_t>(1, f.count);

    const qreal lh = std::max(4.0, ls.rect.height() * (static_cast<qreal>(w) / static_cast<qreal>(ls.total)));
    const qreal rh = std::max(4.0, rs.rect.height() * (static_cast<qreal>(w) / static_cast<qreal>(rs.total)));

    RibbonGeom g;
    g.flow_index = static_cast<int>(i);
    g.x0 = ls.rect.right();
    g.x1 = rs.rect.left();
    g.y0_top = left_cursor[li];
    g.y0_bot = std::min(ls.rect.bottom(), left_cursor[li] + lh);
    g.y1_top = right_cursor[ri];
    g.y1_bot = std::min(rs.rect.bottom(), right_cursor[ri] + rh);
    left_cursor[li] = g.y0_bot;
    right_cursor[ri] = g.y1_bot;
    cache.ribbons.push_back(g);
  }
  return cache;
}

namespace {

QPainterPath build_ribbon_path(const qreal x0, const qreal y0_top, const qreal y0_bot,
                               const qreal x1, const qreal y1_top, const qreal y1_bot) {
  const qreal cx = (x0 + x1) * 0.5;
  QPainterPath path;
  path.moveTo(x0, y0_top);
  path.cubicTo(cx, y0_top, cx, y1_top, x1, y1_top);
  path.lineTo(x1, y1_bot);
  path.cubicTo(cx, y1_bot, cx, y0_bot, x0, y0_bot);
  path.closeSubpath();
  return path;
}

}  // namespace

int HandoffRibbonWidget::hit_test_ribbon(const QPointF& pos, const LayoutCache& layout) const {
  for (const auto& g : layout.ribbons) {
    const QPainterPath path = build_ribbon_path(g.x0, g.y0_top, g.y0_bot, g.x1, g.y1_top, g.y1_bot);
    if (path.contains(pos)) return g.flow_index;
  }
  return -1;
}

QString HandoffRibbonWidget::hit_test_rail(const QPointF& pos, const LayoutCache& layout,
                                           QString* label_out, Provenance* prov_out) const {
  for (const auto& s : layout.left_rails) {
    QRectF hit = s.rect.adjusted(-76.0, -2.0, 4.0, 2.0);
    if (hit.contains(pos)) {
      if (label_out) *label_out = s.label;
      if (prov_out) *prov_out = s.provenance;
      return s.agent_id;
    }
  }
  for (const auto& s : layout.right_rails) {
    QRectF hit = s.rect.adjusted(-4.0, -2.0, 76.0, 2.0);
    if (hit.contains(pos)) {
      if (label_out) *label_out = s.label;
      if (prov_out) *prov_out = s.provenance;
      return s.agent_id;
    }
  }
  return {};
}

void HandoffRibbonWidget::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);

  const ChartColors c = resolve_colors(this, accent_override_);
  const QRectF card = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);
  p.setPen(QPen(c.border, 1.0));
  p.setBrush(c.surface);
  p.drawRoundedRect(card, 10.0, 10.0);

  // Header
  QFont title_f = font();
  title_f.setBold(true);
  p.setFont(title_f);
  p.setPen(c.text);
  p.drawText(QRectF(14.0, 8.0, card.width() - 180.0, 22.0), Qt::AlignLeft | Qt::AlignVCenter,
             QStringLiteral("Handoff Ribbon Flow · %1").arg(window_label_));

  const Provenance agg = aggregate_provenance();
  draw_badge_right(p, card.right() - 12.0, 19.0, provenance_label(agg), provenance_fg(agg, c),
                   provenance_bg(agg, c));

  const QRectF area = plot_rect();
  if (flows_.empty()) {
    p.setFont(font());
    p.setPen(c.muted);
    p.drawText(area, Qt::AlignCenter,
               QStringLiteral("No agent handoffs in %1 window.").arg(window_label_));
    return;
  }

  const LayoutCache layout = compute_layout();
  const QString focus = !hovered_agent_.isEmpty() ? hovered_agent_ : selected_agent_;

  // Ribbons
  for (const auto& g : layout.ribbons) {
    if (g.flow_index < 0 || g.flow_index >= static_cast<int>(flows_.size())) continue;
    const auto& f = flows_[static_cast<size_t>(g.flow_index)];
    const bool hovered = (g.flow_index == hovered_flow_);
    const bool focused =
        !focus.isEmpty() && (f.from_agent == focus || f.to_agent == focus);
    const bool dimmed = (!focus.isEmpty() && !focused && !hovered) ||
                        (hovered_flow_ >= 0 && !hovered);

    QColor col = f.stuck ? c.error
                         : (f.kind == QStringLiteral("wake")
                                ? c.warn
                                : provenance_fg(f.provenance, c));
    QColor fill = col;
    fill.setAlpha(dimmed ? 28 : (hovered ? 145 : 95));
    QColor stroke = col;
    stroke.setAlpha(dimmed ? 55 : 220);

    const QPainterPath path = build_ribbon_path(g.x0, g.y0_top, g.y0_bot, g.x1, g.y1_top, g.y1_bot);
    p.setPen(QPen(stroke, hovered ? 1.8 : 1.1, provenance_pen_style(f.provenance)));
    p.setBrush(fill);
    p.drawPath(path);

    if (f.stuck && !dimmed) {
      const QPointF mid((g.x0 + g.x1) * 0.5,
                        ((g.y0_top + g.y0_bot) * 0.5 + (g.y1_top + g.y1_bot) * 0.5) * 0.5);
      p.setPen(QPen(c.surface, 1.0));
      p.setBrush(c.error);
      p.drawEllipse(mid, 6.0, 6.0);
      QFont bf = font();
      bf.setBold(true);
      bf.setPointSizeF(std::max(7.0, bf.pointSizeF() * 0.78));
      p.setFont(bf);
      p.setPen(QColor(QStringLiteral("#ffffff")));
      p.drawText(QRectF(mid.x() - 6.0, mid.y() - 6.0, 12.0, 12.0), Qt::AlignCenter,
                 QStringLiteral("!"));
    }
  }

  // Rails & labels
  QFont lf = font();
  lf.setPointSizeF(std::max(7.5, lf.pointSizeF() * 0.86));
  p.setFont(lf);

  auto draw_rails = [&](const std::vector<RailSlot>& rails, bool is_left) {
    for (size_t i = 0; i < rails.size(); ++i) {
      const auto& s = rails[i];
      const bool sel = (!selected_agent_.isEmpty() && s.agent_id == selected_agent_) ||
                       (!hovered_agent_.isEmpty() && s.agent_id == hovered_agent_);
      QColor col = s.stuck ? c.error : agent_palette_color(i, c);
      p.setPen(QPen(sel ? c.accent : provenance_fg(s.provenance, c), sel ? 2.0 : 1.1,
                    provenance_pen_style(s.provenance)));
      p.setBrush(col);
      p.drawRoundedRect(s.rect, 4.0, 4.0);

      p.setPen(sel ? c.accent : c.text);
      const QString raw_txt = QStringLiteral("%1 (%2)").arg(s.label).arg(s.total);
      const QFontMetricsF lfm(lf);
      if (is_left) {
        const qreal avail = std::max<qreal>(16.0, s.rect.left() - area.left() - 6.0);
        const QString txt = lfm.elidedText(raw_txt, Qt::ElideRight, avail);
        p.drawText(QRectF(area.left(), s.rect.top(), avail, s.rect.height()),
                   Qt::AlignRight | Qt::AlignVCenter, txt);
      } else {
        const qreal avail = std::max<qreal>(16.0, area.right() - s.rect.right() - 6.0);
        const QString txt = lfm.elidedText(raw_txt, Qt::ElideRight, avail);
        p.drawText(QRectF(s.rect.right() + 6.0, s.rect.top(), avail, s.rect.height()),
                   Qt::AlignLeft | Qt::AlignVCenter, txt);
      }
    }
  };
  draw_rails(layout.left_rails, true);
  draw_rails(layout.right_rails, false);

  // Footer
  QFont leg = font();
  leg.setPointSizeF(std::max(7.0, leg.pointSizeF() * 0.78));
  p.setFont(leg);
  p.setPen(c.muted);
  p.drawText(QRectF(14.0, card.bottom() - 22.0, card.width() - 28.0, 16.0),
             Qt::AlignLeft | Qt::AlignVCenter,
             QStringLiteral("Source -> Target handoffs · Left-click ribbon/agent: Timeline drawer"));
}

void HandoffRibbonWidget::mousePressEvent(QMouseEvent* event) {
  const LayoutCache layout = compute_layout();
  QString rail_label;
  Provenance rail_prov = Provenance::Unknown;
  const QString rail_agent = hit_test_rail(event->position(), layout, &rail_label, &rail_prov);
  if (!rail_agent.isEmpty()) {
    if (event->button() == Qt::LeftButton) {
      set_selected_agent(rail_agent);
      emit agent_clicked(rail_agent);
      emit timeline_drawer_requested(
          rail_agent, rail_label.isEmpty() ? rail_agent : rail_label,
          QStringLiteral("Agent: %1\nProvenance: %2\nWindow: %3")
              .arg(rail_label, provenance_label(rail_prov), window_label_),
          rail_prov);
      event->accept();
      return;
    }
    if (event->button() == Qt::RightButton) {
      emit agent_filter_requested(rail_agent);
      event->accept();
      return;
    }
  }

  const int flow_idx = hit_test_ribbon(event->position(), layout);
  if (flow_idx >= 0 && flow_idx < static_cast<int>(flows_.size())) {
    const auto& f = flows_[static_cast<size_t>(flow_idx)];
    if (event->button() == Qt::LeftButton) {
      set_selected_agent(f.from_agent);
      emit flow_clicked(f.from_agent, f.to_agent);
      QString summary = QStringLiteral("Handoff Ribbon: %1 -> %2\nKind: %3 · Count: %4\nProvenance: %5")
                            .arg(f.from_label.isEmpty() ? f.from_agent : f.from_label,
                                 f.to_label.isEmpty() ? f.to_agent : f.to_label, f.kind)
                            .arg(f.count)
                            .arg(provenance_label(f.provenance));
      if (f.stuck) summary += QStringLiteral("\nState: STUCK / BLOCKED");
      if (!f.detail.isEmpty()) summary += QStringLiteral("\n%1").arg(f.detail);
      emit timeline_drawer_requested(
          f.from_agent,
          QStringLiteral("%1 -> %2").arg(f.from_label.isEmpty() ? f.from_agent : f.from_label,
                                         f.to_label.isEmpty() ? f.to_agent : f.to_label),
          summary, f.provenance);
      event->accept();
      return;
    }
    if (event->button() == Qt::RightButton) {
      emit agent_filter_requested(f.from_agent);
      event->accept();
      return;
    }
  }
  QWidget::mousePressEvent(event);
}

void HandoffRibbonWidget::mouseMoveEvent(QMouseEvent* event) {
  const LayoutCache layout = compute_layout();
  const QString rail_agent = hit_test_rail(event->position(), layout);
  const int flow_idx = rail_agent.isEmpty() ? hit_test_ribbon(event->position(), layout) : -1;
  if (rail_agent != hovered_agent_ || flow_idx != hovered_flow_) {
    hovered_agent_ = rail_agent;
    hovered_flow_ = flow_idx;
    setCursor((!rail_agent.isEmpty() || flow_idx >= 0) ? Qt::PointingHandCursor : Qt::ArrowCursor);
    update();
  }
  if (flow_idx >= 0 && flow_idx < static_cast<int>(flows_.size())) {
    const auto& f = flows_[static_cast<size_t>(flow_idx)];
    QString tip = QStringLiteral("%1 -> %2 · %3 %4 [%5]")
                      .arg(f.from_label.isEmpty() ? f.from_agent : f.from_label,
                           f.to_label.isEmpty() ? f.to_agent : f.to_label)
                      .arg(f.count)
                      .arg(f.kind, provenance_label(f.provenance));
    if (f.stuck) tip += QStringLiteral("\nSTUCK flow");
    if (!f.detail.isEmpty()) tip += QStringLiteral("\n%1").arg(f.detail);
    QToolTip::showText(event->globalPosition().toPoint(), tip, this);
  }
}

void HandoffRibbonWidget::leaveEvent(QEvent* event) {
  hovered_flow_ = -1;
  hovered_agent_.clear();
  setCursor(Qt::ArrowCursor);
  update();
  QWidget::leaveEvent(event);
}

}  // namespace rp::dashboard::ui
