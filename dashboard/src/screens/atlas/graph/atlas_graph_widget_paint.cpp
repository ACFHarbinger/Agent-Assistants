#include "atlas_graph_widget.hpp"

#include "ui/theme/theme_colors.hpp"

#include <QFont>
#include <QFontMetrics>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace rp::dashboard::atlas_graph {

namespace {

QColor kind_fill(const std::string& kind) {
  if (kind == "playable") return QColor("#18332a");
  if (kind == "boss") return QColor("#3a2b12");
  if (kind == "elite") return QColor("#3b2312");
  if (kind == "faction") return QColor("#2a1b33");
  if (kind == "region") return QColor("#152d36");
  return QColor("#2d2220");
}

QColor kind_stroke(const std::string& kind) {
  if (kind == "playable") return QColor("#3e9b78");
  if (kind == "boss") return QColor("#d9a74a");
  if (kind == "elite") return QColor("#e38b3b");
  if (kind == "faction") return QColor("#a57cc4");
  if (kind == "region") return QColor("#48b6d4");
  return QColor("#8c7565");
}

QColor kind_text(const std::string& kind) {
  if (kind == "playable") return QColor("#8ae6c1");
  if (kind == "boss") return QColor("#f6d37b");
  if (kind == "elite") return QColor("#f7ba74");
  if (kind == "faction") return QColor("#e3c6f5");
  if (kind == "region") return QColor("#8ee2f7");
  return QColor("#d4c3b3");
}

QColor edge_color(const std::string& style, bool mechanics) {
  if (mechanics) return QColor("#c07070");
  if (style == "dashed") return QColor("#e38b3b");
  if (style == "bidirectional") return QColor("#8ae6c1");
  if (style == "undirected") return QColor("#c9a0dc");
  return QColor("#c2ae9b");
}

void draw_arrow_head(QPainter& p, QPointF from, QPointF to, const QColor& color) {
  const QPointF dir = to - from;
  const double len = std::hypot(dir.x(), dir.y());
  if (len < 4.0) return;
  const QPointF unit = dir / len;
  const QPointF n(-unit.y(), unit.x());
  const QPointF tip = to;
  const QPointF a = tip - unit * 10.0 + n * 4.5;
  const QPointF b = tip - unit * 10.0 - n * 4.5;
  QPainterPath path;
  path.moveTo(tip);
  path.lineTo(a);
  path.lineTo(b);
  path.closeSubpath();
  p.fillPath(path, color);
}

}  // namespace

void AtlasGraphWidget::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);
  p.fillRect(rect(), ui::theme_color(this, "bg"));

  const int header_h = summary_ ? summary_->height() : 0;
  p.setClipRect(QRect(0, header_h, width(), height() - header_h));

  if (layout_.nodes.empty()) {
    p.setPen(ui::theme_color(this, "text_secondary"));
    p.drawText(rect().adjusted(24, header_h + 24, -24, -24),
               Qt::AlignCenter | Qt::TextWordWrap,
               QStringLiteral("No §7 graph in /lore/index yet."));
    return;
  }

  for (const auto& col : layout_.columns) {
    const QPointF tl = world_to_view(QPointF(col.x, col.y));
    const QPointF br = world_to_view(QPointF(col.x + col.w, col.y + 22.0));
    QFont hf = font();
    hf.setBold(true);
    hf.setPointSizeF(std::max(9.0, 11.0 * zoom_));
    p.setFont(hf);
    p.setPen(ui::theme_color(this, "text_secondary"));
    const QFontMetrics fm(hf);
    const QRectF r(tl, br);
    p.drawText(r, Qt::AlignLeft | Qt::AlignVCenter,
               fm.elidedText(QString::fromStdString(col.label), Qt::ElideRight,
                             static_cast<int>(std::max(24.0, r.width()))));
  }

  const std::string sel_id = selected_id_.toStdString();
  const bool path_active = path_result_.active();

  // Pass 1: non-highlighted edges (dimmed when path overlay is active).
  for (std::size_t idx : view_.visible_edges) {
    const auto& e = layout_.edges[idx];
    if (path_active && is_path_edge(e)) continue;
    const bool sel = !sel_id.empty() && (e.from == sel_id || e.to == sel_id);
    paint_edge(p, e, sel, static_cast<int>(idx) == hovered_edge_, false, path_active);
  }
  // Pass 2: highlighted path edges on top so they are never obscured by background curves.
  if (path_active) {
    for (std::size_t idx : view_.visible_edges) {
      const auto& e = layout_.edges[idx];
      if (!is_path_edge(e)) continue;
      const bool sel = !sel_id.empty() && (e.from == sel_id || e.to == sel_id);
      paint_edge(p, e, sel, static_cast<int>(idx) == hovered_edge_, true, false);
    }
  }

  for (std::size_t idx : view_.visible_nodes) {
    const auto& n = layout_.nodes[idx];
    const bool sel = (n.id == sel_id);
    const bool hi = path_active && is_path_node(n);
    const bool dim = path_active && !hi;
    QString badge;
    if (path_active) {
      if (n.id == path_result_.from_id && n.id == path_result_.to_id) {
        badge = QStringLiteral("A=B");
      } else if (n.id == path_result_.from_id) {
        badge = QStringLiteral("A");
      } else if (n.id == path_result_.to_id) {
        badge = QStringLiteral("B");
      }
    }
    paint_node(p, n, sel, static_cast<int>(idx) == hovered_node_, hi, dim, badge);
  }

  // Labels last, so nodes never cover them. Placed labels never overlap nodes or each other;
  // highlighted path edges and selected/hovered edges are placed first and shown in full.
  for (const auto& lab : labels_) {
    const auto& e = layout_.edges[lab.edge];
    const bool hi = path_active && is_path_edge(e);
    const bool dim = path_active && !hi;
    if (!lab.full && !hi && zoom_ < 0.45) continue;
    QColor color = hi ? (e.style == "dashed" ? QColor("#ffbe76") : QColor("#fce19c"))
                      : edge_color(e.style, e.mechanics);
    if (!hi && lab.full) color = color.lighter(130);
    paint_label(p, QString::fromStdString(lab.text), world_to_view(QPointF(lab.x, lab.y)),
                lab.w * zoom_, color, lab.full || hi, hi, dim);
  }
}

void AtlasGraphWidget::paint_label(QPainter& p, const QString& text, QPointF centre, double box_w,
                                   const QColor& color, bool emphasised, bool highlighted,
                                   bool dimmed) const {
  p.save();
  if (dimmed) p.setOpacity(0.18);
  QFont lf = font();
  // Scales with zoom like the placement estimate, so a label stays inside its placed box.
  lf.setPointSizeF(std::max(6.0, (highlighted ? 8.8 : 8.5) * zoom_));
  if (highlighted) lf.setBold(true);
  p.setFont(lf);
  const QFontMetrics fm(lf);
  // Elide to the placed box (highlighted path labels get generous room so short phrases read cleanly).
  const double effective_w = highlighted ? std::max(box_w * 1.35, 110.0) : box_w;
  const QString shown =
      fm.elidedText(text, Qt::ElideRight, static_cast<int>(std::max(16.0, effective_w)));
  const QRect br = fm.boundingRect(shown);
  const QRectF box(centre.x() - br.width() * 0.5 - 5, centre.y() - br.height() * 0.5 - 2,
                   br.width() + 10, br.height() + 4);
  QColor plate = ui::theme_color(this, highlighted ? "surface" : "bg");
  const auto ink = ui::readable_on(this, color, plate);
  plate.setAlpha(highlighted ? 248 : emphasised ? 240 : 215);
  p.setPen(highlighted ? QPen(ink, 1.1) : QPen(Qt::NoPen));
  p.setBrush(plate);
  p.drawRoundedRect(box, 3.5, 3.5);
  p.setPen(ink);
  p.drawText(box, Qt::AlignCenter, shown);
  p.restore();
}

void AtlasGraphWidget::paint_edge(QPainter& p, const GraphLayoutEdge& e, bool selected,
                                 bool hovered, bool highlighted, bool dimmed) const {
  p.save();
  if (dimmed) p.setOpacity(0.17);
  const QPointF a = world_to_view(QPointF(e.x0, e.y0));
  const QPointF b = world_to_view(QPointF(e.x1, e.y1));
  const QPointF c1((a.x() * 0.55 + b.x() * 0.45), a.y());
  const QPointF c2((a.x() * 0.45 + b.x() * 0.55), b.y());
  QPainterPath path;
  path.moveTo(a);
  path.cubicTo(c1, c2, b);

  QColor color = highlighted ? (e.style == "dashed" ? QColor("#ffad5c") : QColor("#f6d37b"))
                             : edge_color(e.style, e.mechanics);
  const QColor bg = ui::theme_color(this, "bg");
  if (!highlighted && (hovered || selected))
    color = bg.lightnessF() > 0.5 ? color.darker(130) : color.lighter(130);
  if (bg.lightnessF() > 0.5) color = ui::readable_on(this, color, bg);

  if (highlighted) {
    QColor glow = color;
    glow.setAlpha(82);
    QPen glow_pen(glow, 7.6, Qt::SolidLine, Qt::RoundCap);
    p.setPen(glow_pen);
    p.drawPath(path);
  }

  QPen pen(color, highlighted ? 3.2 : (selected ? 2.6 : 1.6));
  if (e.style == "dashed") {
    pen.setStyle(Qt::DashLine);
    pen.setDashPattern(highlighted ? QList<qreal>{7, 4} : QList<qreal>{6, 4});
  } else if (e.style == "undirected") {
    pen.setStyle(Qt::SolidLine);
    pen.setWidthF(highlighted ? 3.4 : (selected ? 3.0 : 2.2));
  } else {
    pen.setStyle(Qt::SolidLine);
  }
  p.setPen(pen);
  p.drawPath(path);

  if (e.style != "undirected") {
    draw_arrow_head(p, c2, b, color);
  }
  if (e.style == "bidirectional") {
    draw_arrow_head(p, c1, a, color);
  }
  p.restore();
}

void AtlasGraphWidget::paint_node(QPainter& p, const GraphLayoutNode& n, bool selected,
                                 bool hovered, bool highlighted, bool dimmed,
                                 const QString& endpoint_badge) const {
  p.save();
  if (dimmed) p.setOpacity(0.24);
  const QPointF c = world_to_view(QPointF(n.x, n.y));
  const double w = n.w * zoom_;
  const double h = n.h * zoom_;
  QRectF box(c.x() - w * 0.5, c.y() - h * 0.5, w, h);
  QColor stroke = kind_stroke(n.kind);
  const QColor surface = ui::theme_color(this, "surface");
  const bool light = surface.lightnessF() > 0.5;
  QColor fill = kind_fill(n.kind);
  if (light) {
    // Tint the card with the category hue, keeping its ink legible on a light desk.
    const auto mix = [](int base, int tint) { return (5 * base + tint) / 6; };
    fill = QColor(mix(surface.red(), stroke.red()), mix(surface.green(), stroke.green()),
                  mix(surface.blue(), stroke.blue()));
  }
  if (hovered) fill = light ? fill.darker(108) : fill.lighter(130);
  if (highlighted) {
    fill = light ? fill.darker(105) : fill.lighter(122);
    stroke = ui::theme_color(this, !endpoint_badge.isEmpty() ? "accent" : "ok");
    QColor halo = stroke;
    halo.setAlpha(68);
    p.setPen(QPen(halo, 5.5));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(box.adjusted(-1.5, -1.5, 1.5, 1.5), 9.0 * zoom_, 9.0 * zoom_);
  } else if (selected) {
    stroke = ui::theme_color(this, "accent");
  }
  if (light) stroke = ui::readable_on(this, stroke, fill);
  p.setBrush(fill);
  QPen pen(stroke, (highlighted || selected) ? 2.6 : 1.4);
  if (n.undecided) pen.setStyle(Qt::DashLine);
  p.setPen(pen);
  p.drawRoundedRect(box, 8.0 * zoom_, 8.0 * zoom_);

  QFont nf = font();
  nf.setBold(true);
  const QRectF text_box = box.adjusted(6, 2, -6, -2);
  const QString name = QString::fromStdString(n.display);
  // Shrink until the (possibly two-line) name fits its box, so no name is clipped.
  double pt = std::clamp(10.0 * zoom_, 6.0, 13.0);
  for (; pt > 6.0; pt -= 0.5) {
    nf.setPointSizeF(pt);
    const QRect need = QFontMetrics(nf).boundingRect(text_box.toAlignedRect(),
                                                     Qt::AlignCenter | Qt::TextWordWrap, name);
    if (need.height() <= text_box.height() + 1 && need.width() <= text_box.width() + 1) break;
  }
  nf.setPointSizeF(pt);
  p.setFont(nf);
  p.setPen(light ? ui::readable_on(this, kind_stroke(n.kind), fill) : kind_text(n.kind));
  p.drawText(text_box, Qt::AlignCenter | Qt::TextWordWrap, name);

  if (!endpoint_badge.isEmpty()) {
    QFont bf = font();
    bf.setBold(true);
    bf.setPointSizeF(std::clamp(8.5 * zoom_, 7.0, 10.0));
    p.setFont(bf);
    const QFontMetrics bfm(bf);
    const double bw = std::max(18.0, static_cast<double>(bfm.horizontalAdvance(endpoint_badge)) + 10.0);
    const double bh = std::max(16.0, static_cast<double>(bfm.height()) + 3.0);
    const QRectF pill(box.left() - 4.0, box.top() - bh * 0.55, bw, bh);
    p.setPen(QPen(ui::theme_color(this, "border_strong"), 1.2));
    p.setBrush(ui::theme_color(this, "accent"));
    p.drawRoundedRect(pill, 4.0, 4.0);
    p.setPen(ui::theme_color(this, "accent_text"));
    p.drawText(pill, Qt::AlignCenter, endpoint_badge);
  }
  p.restore();
}

}  // namespace rp::dashboard::atlas_graph
