#include "ui/charts/hub_charts.hpp"

#include <QEvent>
#include <QFont>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QToolTip>

#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_map>

#include "ui/charts/hub_charts_detail.hpp"

namespace rp::dashboard::ui {

using namespace detail_hub_charts;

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
