#include "atlas_map_widget.hpp"

#include "atlas_map_widget_detail.hpp"

#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace rp::dashboard::atlas {

void AtlasMapWidget::paint_portrait_disc(QPainter& p, const QRectF& rect,
                                         const std::string& char_id, double rim_width,
                                         bool show_mini_badge) {
  const MapCharacterInfo* ch = model_.find_character(char_id);
  const CharacterPortraitSpec empty_spec{};
  const CharacterPortraitSpec& spec = ch ? ch->portrait : empty_spec;
  const PortraitDisplayState state = classify_portrait_state(spec, safe_share_);

  // Trigger async fetch when portrait is available (server handles safe=1 mask when ApiClient set).
  if (spec.available) {
    request_character_portrait(char_id);
  }
  const QString key = portrait_cache_key(char_id, safe_share_);
  const QImage cached = portrait_cache_.value(key);

  p.save();
  p.setRenderHint(QPainter::SmoothPixmapTransform, true);

  // Subtle dark disc shadow.
  p.setPen(Qt::NoPen);
  p.setBrush(QColor(0, 0, 0, 145));
  p.drawEllipse(rect.translated(0.8, 1.2));

  QPainterPath clip;
  clip.addEllipse(rect);

  QColor rim_color = color_doc_rim();
  Qt::PenStyle rim_style = Qt::SolidLine;
  if (ch) {
    if (ch->confidence == "overseer") {
      rim_color = color_overseer_fill();
    } else if (ch->confidence == "inferred") {
      rim_color = color_inferred_rim();
      rim_style = Qt::DashLine;
    } else if (ch->confidence == "open") {
      rim_color = color_open_fill();
      rim_style = Qt::DotLine;
    }
  }

  if (state == PortraitDisplayState::Missing) {
    // Missing portrait: clean dotted "?" placeholder (never invented art).
    p.setBrush(QColor(34, 30, 44, 245));
    p.setPen(QPen(QColor(175, 166, 198), rim_width, Qt::DotLine));
    p.drawEllipse(rect);

    QFont mf = font();
    mf.setBold(true);
    mf.setPixelSize(std::max(10, static_cast<int>(rect.height() * 0.50)));
    p.setFont(mf);
    p.setPen(QColor(225, 220, 238));
    p.drawText(rect, Qt::AlignCenter, "?");
  } else if (state == PortraitDisplayState::SafeMasked) {
    // Safe-for-sharing mask (>T0 or unknown tier under safe=1): render server-returned mask
    // if present, else frosted amber-dashed T0 MASK placeholder (zero raw bytes ever shown).
    p.save();
    p.setClipPath(clip);
    if (!cached.isNull()) {
      p.drawImage(rect, cached);
      p.fillRect(rect, QColor(24, 18, 28, 105));
    } else {
      p.fillRect(rect, QColor(36, 26, 38, 245));
      p.fillRect(rect, QBrush(QColor(246, 173, 120, 42), Qt::BDiagPattern));
    }
    p.restore();

    QPen mpen(color_inferred_rim(), rim_width, Qt::DashLine);
    mpen.setDashPattern({3.0, 2.0});
    p.setPen(mpen);
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(rect);

    QFont mf = font();
    mf.setBold(true);
    mf.setPixelSize(std::max(7, static_cast<int>(rect.height() * (rect.width() >= 28 ? 0.24 : 0.38))));
    p.setFont(mf);
    p.setPen(QColor(255, 214, 168));
    p.drawText(rect, Qt::AlignCenter, rect.width() >= 28 ? "T0 MASK" : "T0");
  } else if (!cached.isNull()) {
    // Normal T0 or T1/T2 (when Safe Share is OFF): circular portrait disc.
    p.save();
    p.setClipPath(clip);
    p.drawImage(rect, cached);
    p.restore();

    QPen rpen(rim_color, rim_width, rim_style);
    if (rim_style == Qt::DashLine) rpen.setDashPattern({3.0, 2.0});
    p.setPen(rpen);
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(rect);

    if (show_mini_badge && rect.width() >= 30.0 && !spec.tier.empty()) {
      const QString badge_txt = QString::fromStdString(spec.tier);
      QFont bf = font();
      bf.setBold(true);
      bf.setPixelSize(8);
      p.setFont(bf);
      const QRectF badge(rect.center().x() - 12.0, rect.bottom() - 9.0, 24.0, 11.0);
      p.setBrush(QColor(20, 16, 26, 232));
      p.setPen(QPen(rim_color, 1.0));
      p.drawRoundedRect(badge, 4.0, 4.0);
      p.setPen(color_panel_text());
      p.drawText(badge, Qt::AlignCenter, badge_txt);
    }
  } else {
    // Loading or no local/server image yet -> crisp monogram disc.
    p.setBrush(QColor(34, 28, 46, 242));
    p.setPen(QPen(rim_color, rim_width, rim_style));
    p.drawEllipse(rect);

    const std::string mono = character_monogram(ch ? ch->name : char_id, false);
    QFont mf = font();
    mf.setBold(true);
    mf.setPixelSize(std::max(8, static_cast<int>(rect.height() * 0.42)));
    p.setFont(mf);
    p.setPen(color_panel_text());
    p.drawText(rect, Qt::AlignCenter, QString::fromStdString(mono));
  }

  p.restore();
}

void AtlasMapWidget::paint_item(QPainter& p, const LaidOutItem& item) {
  p.save();
  if (item.dimmed && !item.selected && !item.hovered) {
    p.setOpacity(0.32);
  }

  const QPointF center = animated_item_pos(item);
  const QPointF delta = center - QPointF(item.sx, item.sy);
  const double r = item.marker_rect.w * 0.5;

  // #303: "Changed since…" subtle ring/glow on changed pins/clusters (static when Motion OFF).
  if (changed_since_enabled_ && change_highlights_.find_item(item)) {
    const double glow =
        animations_enabled_ ? (0.68 + 0.32 * ((selection_pulse_alpha_ - 0.55) / 0.45)) : 0.88;
    paint_pin_changed_glow(p, center, r, item.selected || item.hovered, glow);
    ++last_drawn_changed_pin_count_;
  }

  // L3: Selection / hover halo (animated 2400 ms InOutSine pulse when animations_enabled_).
  if (item.selected || item.hovered) {
    QColor halo = item.selected ? color_selected_halo() : QColor(255, 255, 255, 195);
    if (item.selected) {
      halo.setAlphaF(static_cast<float>(selection_pulse_alpha_));
    }
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(halo, item.selected ? 3.2 : 2.2));
    p.drawEllipse(center, r + 5.5, r + 5.5);
  }

  // Drop shadow for crisp separation on parchment & region art.
  p.setPen(Qt::NoPen);
  p.setBrush(QColor(0, 0, 0, 128));
  p.drawEllipse(center + QPointF(1.5, 2.2), r + 1.2, r + 1.2);

  const QString rid_q = QString::fromStdString(item.id);
  const QRectF disc_rect(center.x() - (r - 1.5), center.y() - (r - 1.5), (r - 1.5) * 2.0,
                         (r - 1.5) * 2.0);

  if (item.is_cluster) {
    // Cluster badge: subtle dark medallion backdrop + solid gold core + cyan dashed outer ring.
    if (item.placement_confidence == PlacementConfidence::Inferred) {
      p.setBrush(QBrush(color_inferred_fill(), Qt::BDiagPattern));
      p.setPen(QPen(color_inferred_rim(), 2.2, Qt::DashLine));
      p.drawEllipse(center, r - 1.5, r - 1.5);
    } else {
      p.save();
      QPainterPath clip;
      clip.addEllipse(disc_rect);
      p.setClipPath(clip);
      p.fillRect(disc_rect, QColor(30, 22, 38, 245));
      if (layout_opts_.show_pin_medallions && !item.member_ids.empty()) {
        const QImage lead = medallion_cache_.value(QString::fromStdString(item.member_ids.front()));
        if (!lead.isNull()) {
          p.setOpacity(p.opacity() * 0.42);
          p.drawImage(disc_rect, lead);
          p.setOpacity(1.0);
        }
      }
      p.restore();
      p.setBrush(Qt::NoBrush);
      p.setPen(QPen(color_overseer_fill(), 2.5, Qt::SolidLine));
      p.drawEllipse(center, r - 1.5, r - 1.5);
    }

    if (item.coord_confidence == CoordConfidence::Drafted) {
      QPen dash_pen(color_draft_ring(), 2.0, Qt::DashLine);
      dash_pen.setDashPattern({4.0, 3.0});
      p.setPen(dash_pen);
      p.setBrush(Qt::NoBrush);
      p.drawEllipse(center, r + 2.8, r + 2.8);
    }

    QFont count_f = font();
    count_f.setBold(true);
    count_f.setPointSizeF(std::max(10.0, count_f.pointSizeF() + 0.5));
    p.setFont(count_f);
    p.setPen(color_overseer_fill());
    p.drawText(QRectF(center.x() - r, center.y() - r, 2.0 * r, 2.0 * r), Qt::AlignCenter,
               QString::number(item.member_ids.size()));
  } else {
    // L4: Individual pin with picked medallion + L3 confidence rim strictly above art!
    if (item.placement_confidence == PlacementConfidence::Inferred) {
      const QPainterPath diamond = diamond_path(center.x(), center.y(), r + 1.5);
      p.fillPath(diamond, QColor(36, 22, 26, 232));
      if (layout_opts_.show_pin_medallions && medallion_desat_cache_.contains(rid_q)) {
        p.save();
        p.setClipPath(diamond);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        p.setOpacity(p.opacity() * 0.65);
        p.drawImage(QRectF(center.x() - r - 1.5, center.y() - r - 1.5, (r + 1.5) * 2.0,
                           (r + 1.5) * 2.0),
                    medallion_desat_cache_[rid_q]);
        p.restore();
      }
      p.fillPath(diamond, QBrush(color_inferred_fill(), Qt::BDiagPattern));
      QPen inf_pen(color_inferred_rim(), 2.2, Qt::DashLine);
      inf_pen.setDashPattern({4.0, 3.0});
      p.setPen(inf_pen);
      p.setBrush(Qt::NoBrush);
      p.drawPath(diamond);

      QFont f = font();
      f.setBold(true);
      p.setFont(f);
      p.setPen(QColor(255, 242, 224));
      p.drawText(QRectF(center.x() - r, center.y() - r, 2.0 * r, 2.0 * r), Qt::AlignCenter, "~");
    } else if (item.placement_confidence == PlacementConfidence::Open) {
      p.setBrush(color_open_fill());
      p.setPen(QPen(QColor(235, 226, 255), 2.0, Qt::DotLine));
      p.drawEllipse(center, r - 1.0, r - 1.0);

      QFont f = font();
      f.setBold(true);
      p.setFont(f);
      p.setPen(QColor(24, 18, 36));
      p.drawText(QRectF(center.x() - r, center.y() - r, 2.0 * r, 2.0 * r), Qt::AlignCenter, "?");
    } else {
      // Overseer-decided placement: picked circular medallion inside solid antique-gold rim!
      const QImage med = layout_opts_.show_pin_medallions ? medallion_cache_.value(rid_q) : QImage();
      if (!med.isNull()) {
        p.save();
        QPainterPath clip;
        clip.addEllipse(disc_rect);
        p.setClipPath(clip);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        p.drawImage(disc_rect, med);
        p.restore();

        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(color_overseer_rim(), 3.6, Qt::SolidLine));
        p.drawEllipse(disc_rect);
        p.setPen(QPen(color_overseer_fill(), 2.2, Qt::SolidLine));
        p.drawEllipse(disc_rect);
      } else {
        p.setBrush(color_overseer_fill());
        p.setPen(QPen(color_overseer_rim(), 2.0, Qt::SolidLine));
        p.drawEllipse(center, r - 1.5, r - 1.5);

        p.setBrush(QColor(255, 250, 236));
        p.setPen(Qt::NoPen);
        p.drawEllipse(center, 3.2, 3.2);
      }

      if (item.has_untyped_link) {
        const QRectF qpill(center.x() - r - 2.0, center.y() - r - 2.0, 14.0, 14.0);
        p.setBrush(color_open_fill());
        p.setPen(QPen(color_overseer_rim(), 1.2));
        p.drawEllipse(qpill);
        QFont qf = font();
        qf.setBold(true);
        qf.setPixelSize(9);
        p.setFont(qf);
        p.setPen(QColor(24, 18, 36));
        p.drawText(qpill, Qt::AlignCenter, "?");
      }
    }

    // L3 (always visible): Separate visual cue for coord_confidence == Drafted or Unknown.
    if (item.coord_confidence == CoordConfidence::Drafted) {
      QPen draft_pen(color_draft_ring(), 2.0, Qt::DashLine);
      draft_pen.setDashPattern({4.0, 3.0});
      p.setPen(draft_pen);
      p.setBrush(Qt::NoBrush);
      p.drawEllipse(center, r + 3.0, r + 3.0);
    } else if (item.coord_confidence == CoordConfidence::Unknown) {
      QPen unk_pen(QColor(210, 190, 255), 1.8, Qt::DotLine);
      p.setPen(unk_pen);
      p.setBrush(Qt::NoBrush);
      p.drawEllipse(center, r + 3.0, r + 3.0);
    }

    // L4 (continued): Character avatar pips on bottom-right shoulder (1 at 1x, up to 3 +N at 2x-4x).
    if (layout_opts_.show_pin_portraits && !item.pip_character_ids.empty() &&
        !item.pip_footprint_rect.empty()) {
      const double pip_d = 18.0;
      const double pip_step = 12.0;
      const double base_x = item.pip_footprint_rect.x + delta.x();
      const double base_y = item.pip_footprint_rect.y + delta.y();
      for (std::size_t k = 0; k < item.pip_character_ids.size(); ++k) {
        const QRectF pr(base_x + static_cast<double>(k) * pip_step, base_y, pip_d, pip_d);
        paint_portrait_disc(p, pr, item.pip_character_ids[k], 1.5, /*show_mini_badge=*/false);
        ++last_drawn_pip_count_;
      }
      if (item.pip_overflow_count > 0) {
        const QRectF ov(base_x + static_cast<double>(item.pip_character_ids.size()) * pip_step,
                        base_y, pip_d, pip_d);
        p.setBrush(QColor(26, 20, 34, 242));
        p.setPen(QPen(color_overseer_fill(), 1.2));
        p.drawEllipse(ov);
        QFont of = font();
        of.setBold(true);
        of.setPixelSize(8);
        p.setFont(of);
        p.setPen(color_overseer_fill());
        p.drawText(ov, Qt::AlignCenter, QString("+%1").arg(item.pip_overflow_count));
      }
    }
  }

  // L5: Decluttered Pin Label Pill (zero overlaps with medallions, pips, or sibling labels).
  if (item.label_visible) {
    const QRectF lr(item.label_rect.x + delta.x(), item.label_rect.y + delta.y(),
                    item.label_rect.w, item.label_rect.h);
    const bool is_inferred = (item.placement_confidence == PlacementConfidence::Inferred);
    const bool is_open = (item.placement_confidence == PlacementConfidence::Open);
    const bool is_draft_coord = (item.coord_confidence == CoordConfidence::Drafted);

    QColor bg = QColor(22, 18, 28, 228);
    QColor border = color_overseer_fill();
    Qt::PenStyle border_style = Qt::SolidLine;
    if (is_inferred) {
      border = color_inferred_rim();
      border_style = Qt::DashLine;
    } else if (is_open) {
      border = color_open_fill();
      border_style = Qt::DotLine;
    } else if (is_draft_coord) {
      border = color_draft_ring();
      border_style = Qt::DashLine;
    }
    if (item.selected) {
      bg = QColor(42, 34, 52, 246);
    }

    p.setBrush(bg);
    QPen lp(border, item.selected ? 1.8 : 1.2, border_style);
    if (border_style == Qt::DashLine) lp.setDashPattern({4.0, 3.0});
    p.setPen(lp);
    p.drawRoundedRect(lr, 5.0, 5.0);

    QFont lf = font();
    lf.setPointSizeF(std::max(8.5, lf.pointSizeF() - 0.5));
    lf.setBold(item.selected || item.is_cluster);
    p.setFont(lf);
    p.setPen(color_panel_text());

    QString text = QString::fromStdString(item.label);
    if (is_inferred && !item.is_cluster) text = "~ " + text;
    else if (is_open && !item.is_cluster) text = "? " + text;

    const QFontMetrics fm(lf);
    const QString elided = fm.elidedText(text, Qt::ElideRight, static_cast<int>(lr.width()) - 10);
    p.drawText(lr.adjusted(6, 0, -6, 0), Qt::AlignVCenter | Qt::AlignLeft, elided);
  }

  p.restore();
}

}  // namespace rp::dashboard::atlas
