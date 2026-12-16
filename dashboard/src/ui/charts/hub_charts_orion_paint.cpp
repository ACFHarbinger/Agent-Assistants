#include "ui/charts/hub_charts.hpp"

#include <QFont>
#include <QFontMetrics>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>

#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_map>

#include "ui/charts/hub_charts_detail.hpp"

namespace rp::dashboard::ui {

using namespace detail_hub_charts;

namespace {

QString agent_initials(const QString& name) {
  const QString trimmed = name.trimmed();
  if (trimmed.isEmpty()) return QStringLiteral("?");
  const QStringList parts = trimmed.split(QChar(' '), Qt::SkipEmptyParts);
  if (parts.size() >= 2) {
    return (parts[0].left(1) + parts[1].left(1)).toUpper();
  }
  return trimmed.left(2).toUpper();
}

}  // namespace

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


}  // namespace rp::dashboard::ui
