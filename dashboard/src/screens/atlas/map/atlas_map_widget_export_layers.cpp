#include "atlas_map_widget.hpp"

#include "atlas_map_widget_detail.hpp"

#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace rp::dashboard::atlas {

void AtlasMapWidget::render_export_buildings(QPainter& p, const ExportSnapshot& snap,
                                             const MapView& logical_view, double lw, double lh,
                                             int pw, int ph, const QRectF& plate_rect) {
  if (snap.buildings_enabled) {
    BuildingLayoutOptions b_opts;
    b_opts.enabled = true;
    b_opts.nudge_mode = snap.nudge_mode;
    b_opts.undecided_only = snap.layout_opts.undecided_only;
    b_opts.search_query = snap.layout_opts.search_query;
    b_opts.selected_region_id = snap.selected_building_region_id;
    b_opts.selected_building_id = snap.selected_building_id;
    b_opts.uv_overrides = snap.building_uv_overrides;
    const auto laid_buildings =
        layout_buildings(snap.model.pins, logical_view, lw, lh, pw, ph, b_opts);

    if (!laid_buildings.empty()) {
      p.save();
      p.setClipRect(plate_rect);
      for (const auto& b : laid_buildings) {
        const double eff_alpha = b.opacity * ((b.dimmed && !b.selected) ? 0.28 : 1.0);
        if (eff_alpha <= 0.01) continue;

        p.save();
        p.setOpacity(eff_alpha);
        const double bscale = b.selected ? 1.08 : 1.0;
        const double s = b.rect.w * bscale;
        const QRectF box(b.sx - s * 0.5, b.sy - s * 0.5, s, s);

        const bool is_inferred = (b.placement_confidence == PlacementConfidence::Inferred);
        const bool is_open = (b.placement_confidence == PlacementConfidence::Open);
        const bool is_drafted = (b.coord_confidence == CoordConfidence::Drafted);

        QColor frame_col = color_overseer_fill();
        Qt::PenStyle frame_style = Qt::SolidLine;
        if (is_inferred) {
          frame_col = color_inferred_rim();
          frame_style = Qt::DashLine;
        } else if (is_open) {
          frame_col = color_open_fill();
          frame_style = Qt::DotLine;
        } else if (is_drafted) {
          frame_col = color_draft_ring();
          frame_style = Qt::DashLine;
        }

        if (snap.changed_since_enabled &&
            snap.change_highlights.find_building(b.region_id, b.building_id)) {
          paint_building_changed_glow(p, box, b.selected, 0.88);
        }

        if (b.selected) {
          p.setBrush(Qt::NoBrush);
          p.setPen(QPen(color_selected_halo(), 2.4));
          p.drawRoundedRect(box.adjusted(-3.5, -3.5, 3.5, 3.5), 7.5, 7.5);
        }

        const QString key = building_cache_key(b.region_id, b.building_id);
        QImage sprite;
        if (b.sprite_allowed) {
          if (b.desaturation > 0.0 && snap.building_sprite_desat.contains(key)) {
            sprite = snap.building_sprite_desat[key];
          } else {
            sprite = snap.building_sprite_cache.value(key);
          }
        }

        if (!sprite.isNull()) {
          p.setPen(Qt::NoPen);
          p.setBrush(QColor(0, 0, 0, 115));
          p.drawEllipse(QRectF(box.left() + s * 0.14, box.bottom() - s * 0.24, s * 0.72, s * 0.26));

          QPen base_pen(frame_col, b.selected ? 2.2 : 1.8, frame_style);
          if (frame_style == Qt::DashLine) base_pen.setDashPattern({4.0, 3.0});
          p.setPen(base_pen);
          p.setBrush(QColor(22, 18, 28, 95));
          p.drawRoundedRect(box.adjusted(1.0, 1.0, -1.0, -1.0), 6.0, 6.0);

          const QRectF inner = box.adjusted(3.0, 3.0, -3.0, -3.0);
          const double aspect = static_cast<double>(sprite.width()) /
                                std::max(1.0, static_cast<double>(sprite.height()));
          QRectF dst = inner;
          if (aspect > 1.0) {
            const double h = inner.width() / aspect;
            dst = QRectF(inner.left(), inner.center().y() - h * 0.5, inner.width(), h);
          } else if (aspect < 1.0) {
            const double w = inner.height() * aspect;
            dst = QRectF(inner.center().x() - w * 0.5, inner.top(), w, inner.height());
          }
          p.drawImage(dst, sprite);
        } else {
          p.setPen(Qt::NoPen);
          p.setBrush(QColor(0, 0, 0, 130));
          p.drawRoundedRect(box.translated(1.2, 1.8), 6.0, 6.0);
          p.setBrush(b.selected ? QColor(36, 28, 48, 236) : QColor(22, 18, 28, 214));
          p.drawRoundedRect(box, 6.0, 6.0);

          if (is_inferred) {
            p.setBrush(QBrush(color_inferred_fill(), Qt::BDiagPattern));
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(box.adjusted(2.0, 2.0, -2.0, -2.0), 4.5, 4.5);
          }

          QPen border_pen(frame_col, b.selected ? 2.2 : 1.7, frame_style);
          if (frame_style == Qt::DashLine) border_pen.setDashPattern({4.0, 3.0});
          p.setPen(border_pen);
          p.setBrush(Qt::NoBrush);
          p.drawRoundedRect(box, 6.0, 6.0);

          const BuildingKind draw_kind = is_open ? BuildingKind::Unknown : b.kind;
          QColor glyph_stroke = color_overseer_fill();
          if (is_open || draw_kind == BuildingKind::Unknown) {
            glyph_stroke = color_open_fill();
          } else if (is_inferred) {
            glyph_stroke = QColor(220, 198, 180);
          }
          const QColor glyph_fill(glyph_stroke.red(), glyph_stroke.green(), glyph_stroke.blue(),
                                  is_inferred ? 24 : 42);
          paint_building_kind_icon(p, box, draw_kind, glyph_stroke, glyph_fill, snap.base_font);
        }

        if (is_inferred) {
          const QRectF badge(box.right() - 10.0, box.top() - 4.0, 13.0, 13.0);
          p.setBrush(QColor(34, 20, 24, 240));
          p.setPen(QPen(color_inferred_rim(), 1.1));
          p.drawEllipse(badge);
          QFont bf = snap.base_font;
          bf.setBold(true);
          bf.setPixelSize(9);
          p.setFont(bf);
          p.setPen(QColor(255, 228, 204));
          p.drawText(badge, Qt::AlignCenter, "~");
        }

        if (b.selected) {
          QFont cf = snap.base_font;
          cf.setBold(true);
          cf.setPixelSize(10);
          const QFontMetrics cfm(cf);
          const QString cap = QString::fromStdString(b.title);
          const int cw = std::min(168, cfm.horizontalAdvance(cap) + 12);
          const QRectF cap_rect(b.sx - cw * 0.5, box.bottom() + 4.0, cw, 16.0);
          p.setBrush(QColor(28, 22, 38, 236));
          p.setPen(QPen(color_selected_halo(), 1.2));
          p.drawRoundedRect(cap_rect, 4.0, 4.0);
          p.setFont(cf);
          p.setPen(color_panel_text());
          p.drawText(cap_rect.adjusted(4, 0, -4, 0), Qt::AlignCenter,
                     cfm.elidedText(cap, Qt::ElideRight, cw - 8));
        }

        p.restore();
      }
      p.restore();
    }
  }
}

void AtlasMapWidget::render_export_legend(QPainter& p, const ExportSnapshot& snap,
                                          bool include_legend, double lw, double lh) {
  if (include_legend && lw >= 360.0 && lh >= 240.0) {
    const bool show_changed_row = snap.changed_since_enabled && !snap.change_highlights.empty();
    const int leg_w = show_changed_row ? 276 : 252;
    const int leg_h = show_changed_row ? 146 : 124;
    const QRect box(12, static_cast<int>(std::llround(lh)) - leg_h - 12, leg_w, leg_h);

    p.save();
    p.setBrush(QColor(22, 18, 28, 218));
    p.setPen(QPen(QColor(227, 184, 87, 100), 1.0));
    p.drawRoundedRect(box, 6, 6);

    QFont f = snap.base_font;
    f.setPointSizeF(std::max(8.0, f.pointSizeF() - 1.2));
    p.setFont(f);

    const int x_icon = box.left() + 18;
    const int x_text = box.left() + 34;
    int y = box.top() + 18;
    const int step = 22;

    p.setBrush(color_overseer_fill());
    p.setPen(QPen(color_overseer_rim(), 1.5));
    p.drawEllipse(QPointF(x_icon, y), 6.0, 6.0);
    p.setPen(color_panel_text());
    p.drawText(x_text, y + 4, "Overseer (reviewed coords)");
    y += step;

    p.setBrush(color_overseer_fill());
    p.setPen(QPen(color_overseer_rim(), 1.2));
    p.drawEllipse(QPointF(x_icon, y), 5.0, 5.0);
    QPen draft_pen(color_draft_ring(), 1.5, Qt::DashLine);
    draft_pen.setDashPattern({3.0, 2.0});
    p.setPen(draft_pen);
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QPointF(x_icon, y), 8.0, 8.0);
    p.setPen(color_panel_text());
    p.drawText(x_text, y + 4, "Overseer (drafted coords)");
    y += step;

    const QPainterPath d = diamond_path(x_icon, y, 7.0);
    p.fillPath(d, QBrush(color_inferred_fill(), Qt::BDiagPattern));
    p.setPen(QPen(color_inferred_rim(), 1.5, Qt::DashLine));
    p.setBrush(Qt::NoBrush);
    p.drawPath(d);
    p.setPen(color_panel_text());
    p.drawText(x_text, y + 4, "Inferred placement (55% desat)");
    y += step;

    p.setBrush(color_open_fill());
    p.setPen(QPen(QColor(235, 226, 255), 1.4, Qt::DotLine));
    p.drawEllipse(QPointF(x_icon, y), 6.5, 6.5);
    p.setPen(color_panel_text());
    p.drawText(x_text, y + 4, "Open / untyped (?)");
    y += step;

    const QRectF bldg_box(x_icon - 7.5, y - 7.5, 15.0, 15.0);
    p.setBrush(QColor(22, 18, 28, 224));
    QPen bldg_pen(color_draft_ring(), 1.3, Qt::DashLine);
    bldg_pen.setDashPattern({3.0, 2.0});
    p.setPen(bldg_pen);
    p.drawRoundedRect(bldg_box, 3.0, 3.0);
    paint_building_kind_icon(p, bldg_box, BuildingKind::Academy, color_overseer_fill(),
                             QColor(227, 184, 87, 45), snap.base_font);
    p.setPen(color_panel_text());
    p.drawText(x_text, y + 4, "Building icon / sprite (1.8x+)");

    if (show_changed_row) {
      y += step;
      p.setBrush(QColor(72, 224, 168, 42));
      p.setPen(QPen(color_changed_ring(), 1.8, Qt::SolidLine));
      p.drawEllipse(QPointF(x_icon, y), 7.0, 7.0);
      p.setPen(color_changed_ring());
      const QFontMetrics lfm(f);
      const QString ch_lbl =
          QString::fromStdString(format_change_legend_label(snap.change_highlights));
      p.drawText(x_text, y + 4, lfm.elidedText(ch_lbl, Qt::ElideRight, leg_w - 42));
    }

    p.restore();
  }
}

}  // namespace rp::dashboard::atlas
