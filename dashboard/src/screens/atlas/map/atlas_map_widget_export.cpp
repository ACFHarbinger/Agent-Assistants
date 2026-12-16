#include "atlas_map_widget.hpp"

#include "atlas_map_widget_detail.hpp"

#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace rp::dashboard::atlas {

void AtlasMapWidget::render_export_snapshot(
    QPainter& p,
    const ExportSnapshot& snap,
    const MapView& logical_view,
    const QRectF& logical_viewport,
    double scale,
    const TileOverlayProvider& plate_painter,
    bool include_legend,
    const std::function<void(int percent, const QString& stage)>& progress_cb,
    const std::atomic<bool>* cancel_flag) {
  auto cancelled = [&]() { return cancel_flag && cancel_flag->load(); };
  auto report = [&](int pct, const QString& stage) {
    if (progress_cb) progress_cb(pct, stage);
  };

  if (!snap.plate_valid || snap.plate_image.isNull() || scale <= 0.0) return;

  const int pw = snap.plate_image.width();
  const int ph = snap.plate_image.height();
  const double lw = logical_viewport.width();
  const double lh = logical_viewport.height();

  p.save();
  p.setRenderHint(QPainter::Antialiasing, true);
  p.setRenderHint(QPainter::TextAntialiasing, true);
  p.setRenderHint(QPainter::SmoothPixmapTransform, true);
  p.scale(scale, scale);

  // L1: Base plate (via AtlasPlatePyramid at full output pixel resolution when provided).
  report(10, QStringLiteral("Drawing world map plate…"));
  if (cancelled()) {
    p.restore();
    return;
  }
  const QRectF plate_rect(logical_view.pan_x, logical_view.pan_y,
                          static_cast<double>(pw) * logical_view.zoom,
                          static_cast<double>(ph) * logical_view.zoom);
  if (plate_painter) {
    plate_painter(p, logical_view,
                  QRect(0, 0, static_cast<int>(std::llround(lw)),
                        static_cast<int>(std::llround(lh))),
                  pw, ph);
  } else {
    p.drawImage(plate_rect, snap.plate_image);
  }
  p.setPen(QPen(QColor(227, 184, 87, 130), 1.5));
  p.setBrush(Qt::NoBrush);
  p.drawRect(plate_rect);

  // L2: Feathered Region Art Vignette Layer (strictly beneath L2.5 buildings & L3/L4/L5 pins).
  report(30, QStringLiteral("Drawing region art vignettes…"));
  if (cancelled()) {
    p.restore();
    return;
  }
  if (snap.region_art_enabled && snap.region_art_opacity > 0.005) {
    p.save();
    p.setClipRect(plate_rect);
    for (const auto& pin : snap.model.pins) {
      if (!zoom_band_visible(pin.zoom_band, logical_view.zoom)) continue;
      if (snap.layout_opts.undecided_only && !pin.is_undecided()) continue;
      const RegionArtStyle st = compute_region_art_style(
          pin.placement_confidence, pin.coord_confidence, logical_view.zoom,
          snap.region_art_opacity, snap.nudge_mode);
      if (!st.allowed || st.effective_opacity <= 0.01) continue;

      const QString rid = QString::fromStdString(pin.id);
      const QImage& vig = (st.desaturation > 0.0 && snap.region_vignette_desat.contains(rid))
                              ? snap.region_vignette_desat[rid]
                              : snap.region_vignette_cache.value(rid);
      if (vig.isNull()) continue;

      double u = pin.u;
      double v = pin.v;
      if (auto it = snap.layout_opts.uv_overrides.find(pin.id);
          it != snap.layout_opts.uv_overrides.end()) {
        u = it->second.x;
        v = it->second.y;
      }
      const Point2D sc = uv_to_screen(logical_view, u, v, pw, ph);
      const double rad = std::clamp(st.radius_plate_px * logical_view.zoom, 34.0, 210.0);
      const QRectF target(sc.x - rad, sc.y - rad, rad * 2.0, rad * 2.0);
      if (!target.intersects(logical_viewport)) continue;

      p.setOpacity(st.effective_opacity);
      p.drawImage(target, vig);
    }
    p.restore();
  }

  // L2.5: Deep-zoom building layer (above region art, below pins).
  report(50, QStringLiteral("Drawing deep-zoom buildings…"));
  if (cancelled()) {
    p.restore();
    return;
  }
  render_export_buildings(p, snap, logical_view, lw, lh, pw, ph, plate_rect);

  // L3 + L4 + L5: Pins, medallions, Safe-Share-filtered portrait pips & decluttered labels.
  report(72, QStringLiteral("Drawing pins, portraits & labels…"));
  if (cancelled()) {
    p.restore();
    return;
  }
  const auto laid_items =
      layout_pins(snap.model.pins, logical_view, lw, lh, pw, ph, snap.layout_opts);

  auto draw_export_portrait = [&](const QRectF& rect, const std::string& char_id,
                                  double rim_width) {
    const MapCharacterInfo* ch = snap.model.find_character(char_id);
    const CharacterPortraitSpec empty_spec{};
    const CharacterPortraitSpec& spec = ch ? ch->portrait : empty_spec;
    const PortraitDisplayState state = classify_portrait_state(spec, snap.safe_share);
    const QImage cached = snap.portrait_cache.value(QString::fromStdString(char_id));

    p.save();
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
      p.setBrush(QColor(34, 30, 44, 245));
      p.setPen(QPen(QColor(175, 166, 198), rim_width, Qt::DotLine));
      p.drawEllipse(rect);
      QFont mf = snap.base_font;
      mf.setBold(true);
      mf.setPixelSize(std::max(10, static_cast<int>(rect.height() * 0.50)));
      p.setFont(mf);
      p.setPen(QColor(225, 220, 238));
      p.drawText(rect, Qt::AlignCenter, "?");
    } else if (state == PortraitDisplayState::SafeMasked) {
      // Safe Share active: draw ONLY server-supplied safe mask (if cached) or frosted T0 MASK.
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

      QFont mf = snap.base_font;
      mf.setBold(true);
      mf.setPixelSize(
          std::max(7, static_cast<int>(rect.height() * (rect.width() >= 28 ? 0.24 : 0.38))));
      p.setFont(mf);
      p.setPen(QColor(255, 214, 168));
      p.drawText(rect, Qt::AlignCenter, rect.width() >= 28 ? "T0 MASK" : "T0");
    } else if (!cached.isNull()) {
      p.save();
      p.setClipPath(clip);
      p.drawImage(rect, cached);
      p.restore();
      QPen rpen(rim_color, rim_width, rim_style);
      if (rim_style == Qt::DashLine) rpen.setDashPattern({3.0, 2.0});
      p.setPen(rpen);
      p.setBrush(Qt::NoBrush);
      p.drawEllipse(rect);
    } else {
      p.setBrush(QColor(34, 28, 46, 242));
      p.setPen(QPen(rim_color, rim_width, rim_style));
      p.drawEllipse(rect);
      const std::string mono = character_monogram(ch ? ch->name : char_id, false);
      QFont mf = snap.base_font;
      mf.setBold(true);
      mf.setPixelSize(std::max(8, static_cast<int>(rect.height() * 0.42)));
      p.setFont(mf);
      p.setPen(color_panel_text());
      p.drawText(rect, Qt::AlignCenter, QString::fromStdString(mono));
    }
    p.restore();
  };

  for (const auto& item : laid_items) {
    p.save();
    if (item.dimmed && !item.selected) p.setOpacity(0.32);

    const QPointF center(item.sx, item.sy);
    const double r = item.marker_rect.w * 0.5;
    if (snap.changed_since_enabled && snap.change_highlights.find_item(item)) {
      paint_pin_changed_glow(p, center, r, item.selected, 0.88);
    }
    if (item.selected) {
      p.setBrush(Qt::NoBrush);
      p.setPen(QPen(color_selected_halo(), 3.0));
      p.drawEllipse(center, r + 5.5, r + 5.5);
    }

    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 128));
    p.drawEllipse(center + QPointF(1.5, 2.2), r + 1.2, r + 1.2);

    const QString rid_q = QString::fromStdString(item.id);
    const QRectF disc_rect(center.x() - (r - 1.5), center.y() - (r - 1.5), (r - 1.5) * 2.0,
                           (r - 1.5) * 2.0);

    if (item.is_cluster) {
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
        if (snap.layout_opts.show_pin_medallions && !item.member_ids.empty()) {
          const QImage lead =
              snap.medallion_cache.value(QString::fromStdString(item.member_ids.front()));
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
      QFont count_f = snap.base_font;
      count_f.setBold(true);
      count_f.setPointSizeF(std::max(10.0, count_f.pointSizeF() + 0.5));
      p.setFont(count_f);
      p.setPen(color_overseer_fill());
      p.drawText(QRectF(center.x() - r, center.y() - r, 2.0 * r, 2.0 * r), Qt::AlignCenter,
                 QString::number(item.member_ids.size()));
    } else {
      if (item.placement_confidence == PlacementConfidence::Inferred) {
        const QPainterPath diamond = diamond_path(center.x(), center.y(), r + 1.5);
        p.fillPath(diamond, QColor(36, 22, 26, 232));
        if (snap.layout_opts.show_pin_medallions && snap.medallion_desat_cache.contains(rid_q)) {
          p.save();
          p.setClipPath(diamond);
          p.setOpacity(p.opacity() * 0.65);
          p.drawImage(QRectF(center.x() - r - 1.5, center.y() - r - 1.5, (r + 1.5) * 2.0,
                             (r + 1.5) * 2.0),
                      snap.medallion_desat_cache[rid_q]);
          p.restore();
        }
        p.fillPath(diamond, QBrush(color_inferred_fill(), Qt::BDiagPattern));
        QPen inf_pen(color_inferred_rim(), 2.2, Qt::DashLine);
        inf_pen.setDashPattern({4.0, 3.0});
        p.setPen(inf_pen);
        p.setBrush(Qt::NoBrush);
        p.drawPath(diamond);
        QFont f = snap.base_font;
        f.setBold(true);
        p.setFont(f);
        p.setPen(QColor(255, 242, 224));
        p.drawText(QRectF(center.x() - r, center.y() - r, 2.0 * r, 2.0 * r), Qt::AlignCenter, "~");
      } else if (item.placement_confidence == PlacementConfidence::Open) {
        p.setBrush(color_open_fill());
        p.setPen(QPen(QColor(235, 226, 255), 2.0, Qt::DotLine));
        p.drawEllipse(center, r - 1.0, r - 1.0);
        QFont f = snap.base_font;
        f.setBold(true);
        p.setFont(f);
        p.setPen(QColor(24, 18, 36));
        p.drawText(QRectF(center.x() - r, center.y() - r, 2.0 * r, 2.0 * r), Qt::AlignCenter, "?");
      } else {
        const QImage med =
            snap.layout_opts.show_pin_medallions ? snap.medallion_cache.value(rid_q) : QImage();
        if (!med.isNull()) {
          p.save();
          QPainterPath clip;
          clip.addEllipse(disc_rect);
          p.setClipPath(clip);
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
          QFont qf = snap.base_font;
          qf.setBold(true);
          qf.setPixelSize(9);
          p.setFont(qf);
          p.setPen(QColor(24, 18, 36));
          p.drawText(qpill, Qt::AlignCenter, "?");
        }
      }

      if (item.coord_confidence == CoordConfidence::Drafted) {
        QPen draft_pen(color_draft_ring(), 2.0, Qt::DashLine);
        draft_pen.setDashPattern({4.0, 3.0});
        p.setPen(draft_pen);
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(center, r + 3.0, r + 3.0);
      } else if (item.coord_confidence == CoordConfidence::Unknown) {
        p.setPen(QPen(QColor(210, 190, 255), 1.8, Qt::DotLine));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(center, r + 3.0, r + 3.0);
      }

      if (snap.layout_opts.show_pin_portraits && !item.pip_character_ids.empty() &&
          !item.pip_footprint_rect.empty()) {
        const double pip_d = 18.0;
        const double pip_step = 12.0;
        const double base_x = item.pip_footprint_rect.x;
        const double base_y = item.pip_footprint_rect.y;
        for (std::size_t k = 0; k < item.pip_character_ids.size(); ++k) {
          const QRectF pr(base_x + static_cast<double>(k) * pip_step, base_y, pip_d, pip_d);
          draw_export_portrait(pr, item.pip_character_ids[k], 1.5);
        }
        if (item.pip_overflow_count > 0) {
          const QRectF ov(base_x + static_cast<double>(item.pip_character_ids.size()) * pip_step,
                          base_y, pip_d, pip_d);
          p.setBrush(QColor(26, 20, 34, 242));
          p.setPen(QPen(color_overseer_fill(), 1.2));
          p.drawEllipse(ov);
          QFont of = snap.base_font;
          of.setBold(true);
          of.setPixelSize(8);
          p.setFont(of);
          p.setPen(color_overseer_fill());
          p.drawText(ov, Qt::AlignCenter, QString("+%1").arg(item.pip_overflow_count));
        }
      }
    }

    if (item.label_visible) {
      const QRectF lr(item.label_rect.x, item.label_rect.y, item.label_rect.w, item.label_rect.h);
      const bool is_inferred = (item.placement_confidence == PlacementConfidence::Inferred);
      const bool is_open = (item.placement_confidence == PlacementConfidence::Open);
      const bool is_draft_coord = (item.coord_confidence == CoordConfidence::Drafted);

      QColor bg = item.selected ? QColor(42, 34, 52, 246) : QColor(22, 18, 28, 228);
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

      p.setBrush(bg);
      QPen lp(border, item.selected ? 1.8 : 1.2, border_style);
      if (border_style == Qt::DashLine) lp.setDashPattern({4.0, 3.0});
      p.setPen(lp);
      p.drawRoundedRect(lr, 5.0, 5.0);

      QFont lf = snap.base_font;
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

  // Optional bottom-left confidence legend (mirrors paint_legend exactly).
  report(90, QStringLiteral("Drawing confidence legend…"));
  render_export_legend(p, snap, include_legend, lw, lh);

  p.restore();
  report(100, QStringLiteral("Map scene rendered."));
}

}  // namespace rp::dashboard::atlas
