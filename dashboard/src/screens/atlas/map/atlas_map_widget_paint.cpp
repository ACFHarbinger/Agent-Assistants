#include "atlas_map_widget.hpp"

#include "atlas_map_widget_detail.hpp"

#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace rp::dashboard::atlas {

// ---------------------------------------------------------------------------
// Painting — Strict 6-Layer Z-Order (100% CPU QPainter, U0 §5)
// ---------------------------------------------------------------------------

void AtlasMapWidget::paintEvent(QPaintEvent* /*event*/) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);
  p.setRenderHint(QPainter::TextAntialiasing, true);

  p.fillRect(rect(), QColor(20, 17, 25));

  last_drawn_pin_count_ = 0;
  last_drawn_region_art_count_ = 0;
  last_drawn_building_count_ = 0;
  last_drawn_pip_count_ = 0;
  last_drawn_changed_pin_count_ = 0;
  last_drawn_changed_building_count_ = 0;
  last_hover_change_text_.clear();
  hover_card_visible_ = false;
  hover_card_rect_ = QRect();

  if (plate_loading_) {
    p.setPen(color_panel_text());
    p.drawText(rect(), Qt::AlignCenter, "Verifying locked world map plate (SHA-256)...");
    return;
  }

  // L1: Base plate (or dimmed preview on mismatch).
  paint_plate(p);

  // Roadmap Rule 6: refuse to draw region art, buildings, AND pins on SHA-256 / size mismatch!
  if (!plate_valid()) {
    if (plate_validation_.reason.empty()) {
      p.setPen(color_panel_text());
      p.drawText(rect(), Qt::AlignCenter, "Waiting for map plate metadata from the lore index.");
    } else {
      paint_hash_mismatch_banner(p);
    }
    return;
  }

  // L1 (continued): Validated AtlasPlatePyramid / tile overlay.
  if (tile_overlay_provider_) {
    p.save();
    tile_overlay_provider_(p, view_, rect(), plate_image_.width(), plate_image_.height());
    p.restore();
    if (overlay_replaces_plate_) {
      p.save();
      p.setPen(QPen(QColor(227, 184, 87, 130), 1.5));
      p.setBrush(Qt::NoBrush);
      p.drawRect(QRectF(view_.pan_x, view_.pan_y, plate_image_.width() * view_.zoom,
                        plate_image_.height() * view_.zoom));
      p.restore();
    }
  }

  // L2: Feathered Region Art Vignette Layer (strictly beneath L2.5 buildings & L3/L4/L5 pins).
  if (region_art_enabled_ && region_art_opacity_ > 0.005) {
    paint_region_art_layer(p);
  }

  // L2.5 (U8b #284): Deep-zoom building layer (above region art, strictly below pins).
  const LaidOutBuilding* hovered_bldg = nullptr;
  if (buildings_enabled_ && !laid_out_buildings_.empty()) {
    paint_building_layer(p);
    for (const auto& b : laid_out_buildings_) {
      if (b.hovered) hovered_bldg = &b;
    }
  }

  // L3 + L4 + L5: Confidence halos, pin medallions + portrait pips, and decluttered labels.
  const LaidOutItem* hovered_item = nullptr;
  for (const auto& item : laid_out_) {
    paint_item(p, item);
    ++last_drawn_pin_count_;
    if (item.hovered) hovered_item = &item;
  }

  // L6: Animated floating portrait or building hover card + bottom-left confidence legend.
  if (hovered_item) {
    paint_hover_card(p, *hovered_item);
  } else if (hovered_bldg) {
    paint_building_hover_card(p, *hovered_bldg);
  }

  if (show_hud_) {
    paint_legend(p);
  }
}

void AtlasMapWidget::paint_plate(QPainter& p) {
  if (plate_image_.isNull()) return;
  const QRectF dst(view_.pan_x, view_.pan_y,
                   static_cast<double>(plate_image_.width()) * view_.zoom,
                   static_cast<double>(plate_image_.height()) * view_.zoom);

  p.save();
  p.setRenderHint(QPainter::SmoothPixmapTransform, view_.zoom < 2.2);
  if (!plate_valid()) {
    p.setOpacity(0.28);
  }
  if (!(overlay_replaces_plate_ && plate_valid())) {
    p.drawImage(dst, plate_image_);
  }
  p.setOpacity(1.0);

  p.setPen(QPen(plate_valid() ? QColor(227, 184, 87, 130) : QColor(235, 95, 85, 210), 1.5));
  p.setBrush(Qt::NoBrush);
  p.drawRect(dst);
  p.restore();
}

void AtlasMapWidget::paint_region_art_layer(QPainter& p) {
  const int pw = plate_image_.width();
  const int ph = plate_image_.height();
  if (pw <= 0 || ph <= 0) return;

  p.save();
  p.setRenderHint(QPainter::SmoothPixmapTransform, true);
  // Clip strictly to the validated plate rect so vignettes never spill into dark margin.
  const QRectF plate_rect(view_.pan_x, view_.pan_y, pw * view_.zoom, ph * view_.zoom);
  p.setClipRect(plate_rect);

  for (const auto& pin : model_.pins) {
    if (!zoom_band_visible(pin.zoom_band, view_.zoom)) continue;
    if (layout_opts_.undecided_only && !pin.is_undecided()) continue;

    const RegionArtStyle st = compute_region_art_style(
        pin.placement_confidence, pin.coord_confidence, view_.zoom, region_art_opacity_,
        nudge_mode_);
    if (!st.allowed || st.effective_opacity <= 0.01) continue;

    const QString rid = QString::fromStdString(pin.id);
    const QImage& vig = (st.desaturation > 0.0 && region_vignette_desat_.contains(rid))
                            ? region_vignette_desat_[rid]
                            : region_vignette_cache_.value(rid);
    if (vig.isNull()) continue;

    const Point2D uv = current_uv(pin.id);
    const Point2D sc = uv_to_screen(view_, uv.x, uv.y, pw, ph);
    const double rad = std::clamp(st.radius_plate_px * view_.zoom, 34.0, 210.0);
    const QRectF target(sc.x - rad, sc.y - rad, rad * 2.0, rad * 2.0);
    if (!target.intersects(QRectF(rect()))) continue;

    p.setOpacity(st.effective_opacity);
    p.drawImage(target, vig);
    ++last_drawn_region_art_count_;
  }
  p.restore();
}

void AtlasMapWidget::paint_building_layer(QPainter& p) {
  const int pw = plate_image_.width();
  const int ph = plate_image_.height();
  if (pw <= 0 || ph <= 0 || laid_out_buildings_.empty()) return;

  p.save();
  p.setRenderHint(QPainter::Antialiasing, true);
  p.setRenderHint(QPainter::SmoothPixmapTransform, true);
  const QRectF plate_rect(view_.pan_x, view_.pan_y, pw * view_.zoom, ph * view_.zoom);
  p.setClipRect(plate_rect);

  for (const auto& b : laid_out_buildings_) {
    const double eff_alpha =
        b.opacity * ((b.dimmed && !b.hovered && !b.selected) ? 0.28 : 1.0);
    if (eff_alpha <= 0.01) continue;

    p.save();
    p.setOpacity(eff_alpha);

    const double scale = b.hovered ? 1.10 : (b.selected ? 1.08 : 1.0);
    const double s = b.rect.w * scale;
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

    // #303: "Changed since…" subtle ring/glow on changed buildings (static when Motion OFF).
    if (changed_since_enabled_ && change_highlights_.find_building(b.region_id, b.building_id)) {
      const double glow =
          animations_enabled_ ? (0.68 + 0.32 * ((selection_pulse_alpha_ - 0.55) / 0.45)) : 0.88;
      paint_building_changed_glow(p, box, b.selected || b.hovered, glow);
      ++last_drawn_changed_building_count_;
    }

    // Hover / selection highlight halo (selection uses pulse alpha when animations enabled).
    if (b.hovered || b.selected) {
      QColor halo = b.selected ? color_selected_halo() : QColor(255, 240, 195, 225);
      if (b.selected) {
        halo.setAlphaF(static_cast<float>(selection_pulse_alpha_));
      }
      p.setBrush(Qt::NoBrush);
      p.setPen(QPen(halo, b.selected ? 2.6 : 1.9));
      p.drawRoundedRect(box.adjusted(-3.5, -3.5, 3.5, 3.5), 7.5, 7.5);
    }

    // Optional sprite: the bare landmark icon (override, repo, then data dir; see atlas_model.hpp).
    const QString key = building_cache_key(b.region_id, b.building_id);
    QImage sprite;
    if (b.sprite_allowed) {
      if (b.desaturation > 0.0 && building_sprite_desat_.contains(key)) {
        sprite = building_sprite_desat_[key];
      } else {
        sprite = building_sprite_cache_.value(key);
      }
    }

    if (!sprite.isNull()) {
      // Real picked sprite replaces the icon while keeping confidence ring visible (Rule 3).
      p.setPen(Qt::NoPen);
      p.setBrush(QColor(0, 0, 0, 115));
      p.drawEllipse(QRectF(box.left() + s * 0.14, box.bottom() - s * 0.24, s * 0.72, s * 0.26));

      QPen base_pen(frame_col, (b.hovered || b.selected) ? 2.2 : 1.8, frame_style);
      if (frame_style == Qt::DashLine) base_pen.setDashPattern({4.0, 3.0});
      p.setPen(base_pen);
      p.setBrush(b.hovered ? QColor(34, 26, 46, 130) : QColor(22, 18, 28, 95));
      p.drawRoundedRect(box.adjusted(1.0, 1.0, -1.0, -1.0), 6.0, 6.0);

      // Aspect-preserving sprite inside padded frame.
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
      // Missing sprite -> distinct CPU QPainter icon for `b.kind` ("?" for null/unknown, Rule 5).
      p.setPen(Qt::NoPen);
      p.setBrush(QColor(0, 0, 0, 130));
      p.drawRoundedRect(box.translated(1.2, 1.8), 6.0, 6.0);

      p.setBrush((b.hovered || b.selected) ? QColor(36, 28, 48, 236) : QColor(22, 18, 28, 214));
      p.drawRoundedRect(box, 6.0, 6.0);

      if (is_inferred) {
        p.setBrush(QBrush(color_inferred_fill(), Qt::BDiagPattern));
        p.setPen(Qt::NoPen);
        p.drawRoundedRect(box.adjusted(2.0, 2.0, -2.0, -2.0), 4.5, 4.5);
      }

      // Outer confidence border (solid gold / cyan dashed / amber dashed / dotted violet).
      QPen border_pen(frame_col, (b.hovered || b.selected) ? 2.2 : 1.7, frame_style);
      if (frame_style == Qt::DashLine) border_pen.setDashPattern({4.0, 3.0});
      p.setPen(border_pen);
      p.setBrush(Qt::NoBrush);
      p.drawRoundedRect(box, 6.0, 6.0);

      const BuildingKind draw_kind = is_open ? BuildingKind::Unknown : b.kind;
      QColor glyph_stroke = color_overseer_fill();
      if (is_open) {
        glyph_stroke = color_open_fill();
      } else if (is_inferred) {
        // Desaturated warm ivory/amber tint matching 55% inferred desaturation rule.
        glyph_stroke = QColor(220, 198, 180);
      } else if (draw_kind == BuildingKind::Unknown) {
        glyph_stroke = color_open_fill();
      }
      const QColor glyph_fill(glyph_stroke.red(), glyph_stroke.green(), glyph_stroke.blue(),
                              is_inferred ? 24 : 42);
      paint_building_kind_icon(p, box, draw_kind, glyph_stroke, glyph_fill, font());
    }

    // Inferred '~' corner pip so inferred buildings remain unmistakable even with a sprite.
    if (is_inferred) {
      const QRectF badge(box.right() - 10.0, box.top() - 4.0, 13.0, 13.0);
      p.setBrush(QColor(34, 20, 24, 240));
      p.setPen(QPen(color_inferred_rim(), 1.1));
      p.drawEllipse(badge);
      QFont bf = font();
      bf.setBold(true);
      bf.setPixelSize(9);
      p.setFont(bf);
      p.setPen(QColor(255, 228, 204));
      p.drawText(badge, Qt::AlignCenter, "~");
    }

    // Compact title micro-pill below a selected building (when not already covered by hover card).
    if (b.selected && !b.hovered) {
      QFont cf = font();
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

    ++last_drawn_building_count_;
    p.restore();
  }

  p.restore();
}

void AtlasMapWidget::paint_hash_mismatch_banner(QPainter& p) {
  const int card_w = std::min(width() - 40, 560);
  const int card_h = 152;
  const QRect card((width() - card_w) / 2, (height() - card_h) / 2, card_w, card_h);

  p.save();
  p.setBrush(QColor(34, 16, 22, 242));
  p.setPen(QPen(QColor(235, 95, 85), 2.0));
  p.drawRoundedRect(card, 10, 10);

  QFont title_f = font();
  title_f.setBold(true);
  title_f.setPointSizeF(std::max(11.0, title_f.pointSizeF() + 2.0));
  p.setFont(title_f);
  p.setPen(QColor(255, 132, 122));
  p.drawText(card.adjusted(18, 14, -18, -100), Qt::AlignLeft | Qt::AlignVCenter,
             "Plate Integrity Guard: Pins, Buildings & Region Art Refused");

  QFont body_f = font();
  body_f.setPointSizeF(std::max(9.0, body_f.pointSizeF()));
  p.setFont(body_f);
  p.setPen(color_panel_text());
  p.drawText(card.adjusted(18, 48, -18, -42), Qt::AlignLeft | Qt::TextWordWrap,
             QString::fromStdString(plate_validation_.reason));

  QStringList expected;
  if (plate_validation_.expected_width > 0 && plate_validation_.expected_height > 0) {
    expected << QStringLiteral("%1x%2")
                    .arg(plate_validation_.expected_width)
                    .arg(plate_validation_.expected_height);
  }
  if (!plate_validation_.expected_sha256.empty()) {
    expected << QString::fromStdString(plate_validation_.expected_sha256.substr(0, 16) + "...");
  }
  if (!expected.isEmpty()) {
    p.setPen(color_panel_muted());
    p.drawText(card.adjusted(18, card_h - 34, -18, -10), Qt::AlignLeft | Qt::AlignVCenter,
               QStringLiteral("Expected: %1").arg(expected.join(QStringLiteral(" · "))));
  }
  p.restore();
}

void AtlasMapWidget::paint_legend(QPainter& p) {
  if (width() < 360 || height() < 240) return;

  const bool show_changed_row = changed_since_enabled_ && !change_highlights_.empty();
  const int leg_w = show_changed_row ? 276 : 252;
  const int leg_h = show_changed_row ? 146 : 124;
  const QRect box(12, height() - leg_h - 12, leg_w, leg_h);

  p.save();
  p.setBrush(QColor(22, 18, 28, 218));
  p.setPen(QPen(QColor(227, 184, 87, 100), 1.0));
  p.drawRoundedRect(box, 6, 6);

  QFont f = font();
  f.setPointSizeF(std::max(8.0, f.pointSizeF() - 1.2));
  p.setFont(f);

  const int x_icon = box.left() + 18;
  const int x_text = box.left() + 34;
  int y = box.top() + 18;
  const int step = 22;

  // Row 1: Overseer + reviewed
  p.setBrush(color_overseer_fill());
  p.setPen(QPen(color_overseer_rim(), 1.5));
  p.drawEllipse(QPointF(x_icon, y), 6.0, 6.0);
  p.setPen(color_panel_text());
  p.drawText(x_text, y + 4, "Overseer (reviewed coords)");
  y += step;

  // Row 2: Overseer + drafted coords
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

  // Row 3: Inferred
  const QPainterPath d = diamond_path(x_icon, y, 7.0);
  p.fillPath(d, QBrush(color_inferred_fill(), Qt::BDiagPattern));
  p.setPen(QPen(color_inferred_rim(), 1.5, Qt::DashLine));
  p.setBrush(Qt::NoBrush);
  p.drawPath(d);
  p.setPen(color_panel_text());
  p.drawText(x_text, y + 4, "Inferred placement (55% desat)");
  y += step;

  // Row 4: Open / untyped "?"
  p.setBrush(color_open_fill());
  p.setPen(QPen(QColor(235, 226, 255), 1.4, Qt::DotLine));
  p.drawEllipse(QPointF(x_icon, y), 6.5, 6.5);
  p.setPen(color_panel_text());
  p.drawText(x_text, y + 4, "Open / untyped (?)");
  y += step;

  // Row 5: Deep-zoom building type icons & sprites (readable at 1.8x+)
  const QRectF bldg_box(x_icon - 7.5, y - 7.5, 15.0, 15.0);
  p.setBrush(QColor(22, 18, 28, 224));
  QPen bldg_pen(color_draft_ring(), 1.3, Qt::DashLine);
  bldg_pen.setDashPattern({3.0, 2.0});
  p.setPen(bldg_pen);
  p.drawRoundedRect(bldg_box, 3.0, 3.0);
  paint_building_kind_icon(p, bldg_box, BuildingKind::Academy, color_overseer_fill(),
                           QColor(227, 184, 87, 45), font());
  p.setPen(color_panel_text());
  p.drawText(x_text, y + 4, "Building icon / sprite (1.8x+)");

  if (show_changed_row) {
    y += step;
    p.setBrush(QColor(72, 224, 168, 42));
    p.setPen(QPen(color_changed_ring(), 1.8, Qt::SolidLine));
    p.drawEllipse(QPointF(x_icon, y), 7.0, 7.0);
    p.setPen(color_changed_ring());
    const QFontMetrics lfm(f);
    const QString ch_lbl = QString::fromStdString(format_change_legend_label(change_highlights_));
    p.drawText(x_text, y + 4, lfm.elidedText(ch_lbl, Qt::ElideRight, leg_w - 42));
  }

  p.restore();
}

}  // namespace rp::dashboard::atlas
