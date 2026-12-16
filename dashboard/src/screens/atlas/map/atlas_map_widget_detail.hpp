// Helpers shared by the atlas_map_widget*.cpp parts. Include only from those files.
#pragma once

#include "atlas_model.hpp"

#include <QColor>
#include <QDir>
#include <QFont>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPointF>
#include <QRadialGradient>
#include <QRect>
#include <QRectF>
#include <QString>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

namespace rp::dashboard::atlas {

namespace detail_atlas_map_widget {

inline constexpr double kWheelZoomStep = 1.18;
inline constexpr double kButtonZoomStep = 1.35;
inline constexpr double kDragThresholdPx = 5.0;

inline QColor color_overseer_fill() { return QColor(227, 184, 87); }       // warm antique gold
inline QColor color_overseer_rim() { return QColor(28, 22, 16); }          // dark ink
inline QColor color_doc_rim() { return QColor(86, 196, 146); }             // emerald doc ring
inline QColor color_draft_ring() { return QColor(126, 214, 232); }         // crisp cyan dashed ring
inline QColor color_inferred_fill() { return QColor(224, 122, 95, 210); }  // amber-coral hatched
inline QColor color_inferred_rim() { return QColor(246, 173, 120); }       // warm dashed rim
inline QColor color_open_fill() { return QColor(156, 136, 214, 220); }     // muted violet "?"
inline QColor color_selected_halo() { return QColor(255, 240, 175, 235); }
inline QColor color_changed_ring() { return QColor(72, 224, 168); }  // luminous emerald-jade (#303)
inline QColor color_panel_bg() { return QColor(22, 18, 28, 242); }

inline void paint_pin_changed_glow(QPainter& p, const QPointF& center, double radius, bool also_selected,
                            double glow_strength) {
  const double ring_r = radius + (also_selected ? 8.6 : 6.2);
  const double glow_outer = ring_r + 6.5;
  const double s = std::clamp(glow_strength, 0.0, 1.0);

  p.save();
  QRadialGradient grad(center, glow_outer);
  grad.setColorAt(0.0, QColor(72, 224, 168, 0));
  grad.setColorAt(std::clamp((radius + 1.0) / glow_outer, 0.0, 0.85), QColor(72, 224, 168, 0));
  grad.setColorAt(std::clamp(ring_r / glow_outer, 0.1, 0.92),
                  QColor(72, 224, 168, static_cast<int>(std::llround(86.0 * s))));
  grad.setColorAt(1.0, QColor(72, 224, 168, 0));
  p.setPen(Qt::NoPen);
  p.setBrush(grad);
  p.drawEllipse(center, glow_outer, glow_outer);

  QColor ring = color_changed_ring();
  ring.setAlpha(static_cast<int>(std::llround(226.0 * s)));
  p.setBrush(Qt::NoBrush);
  p.setPen(QPen(ring, 2.0, Qt::SolidLine));
  p.drawEllipse(center, ring_r, ring_r);
  p.restore();
}

inline void paint_building_changed_glow(QPainter& p, const QRectF& box, bool also_selected,
                                 double glow_strength) {
  const double pad = also_selected ? 6.0 : 4.0;
  const double s = std::clamp(glow_strength, 0.0, 1.0);

  p.save();
  p.setBrush(Qt::NoBrush);
  QColor outer = color_changed_ring();
  outer.setAlpha(static_cast<int>(std::llround(68.0 * s)));
  p.setPen(QPen(outer, 5.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
  p.drawRoundedRect(box.adjusted(-pad - 1.2, -pad - 1.2, pad + 1.2, pad + 1.2), 8.5, 8.5);

  QColor ring = color_changed_ring();
  ring.setAlpha(static_cast<int>(std::llround(224.0 * s)));
  p.setPen(QPen(ring, 1.9, Qt::SolidLine));
  p.drawRoundedRect(box.adjusted(-pad, -pad, pad, pad), 7.5, 7.5);
  p.restore();
}
inline QColor color_panel_text() { return QColor(242, 236, 226); }
inline QColor color_panel_muted() { return QColor(180, 172, 164); }

inline QPainterPath diamond_path(double cx, double cy, double r) {
  QPainterPath path;
  path.moveTo(cx, cy - r);
  path.lineTo(cx + r, cy);
  path.lineTo(cx, cy + r);
  path.lineTo(cx - r, cy);
  path.closeSubpath();
  return path;
}

// Display-only strip of raw markdown emphasis markers (**bold** / __bold__) in blurbs.
inline QString clean_display_blurb(const std::string& raw) {
  QString s = QString::fromStdString(raw);
  s.replace("**", "");
  s.replace("__", "");
  return s;
}

// Top-weighted head-and-shoulders square crop (matching U3 AtlasAvatarWidget framing)
// scaled smoothly to target_px. Pure CPU QImage (safe off UI thread).
inline QImage crop_portrait_square(const QImage& src, int target_px) {
  if (src.isNull() || target_px <= 0) return {};
  const int w = src.width();
  const int h = src.height();
  QRect crop;
  if (h > static_cast<int>(w * 1.15)) {
    // Tall portrait / full-body sheet: frame upper torso & head.
    const int side = std::min(w, static_cast<int>(std::llround(h * 0.56)));
    const int x = (w - side) / 2;
    const int y = std::clamp(static_cast<int>(std::llround(h * 0.04)), 0, std::max(0, h - side));
    crop = QRect(x, y, side, side);
  } else {
    const int side = std::min(w, h);
    crop = QRect((w - side) / 2, (h - side) / 2, side, side);
  }
  return src.copy(crop)
      .scaled(target_px, target_px, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation)
      .convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

// Desaturates an ARGB32 image by factor in [0..1] (e.g. 0.55 for inferred regions).
inline QImage desaturate_image(const QImage& src, double amount) {
  if (src.isNull()) return {};
  const double a = std::clamp(amount, 0.0, 1.0);
  QImage img = src.convertToFormat(QImage::Format_ARGB32);
  const int h = img.height();
  const int w = img.width();
  for (int y = 0; y < h; ++y) {
    auto* row = reinterpret_cast<QRgb*>(img.scanLine(y));
    for (int x = 0; x < w; ++x) {
      const QRgb px = row[x];
      const int alpha = qAlpha(px);
      if (alpha == 0) continue;
      const int r = qRed(px);
      const int g = qGreen(px);
      const int b = qBlue(px);
      const double luma = 0.299 * r + 0.587 * g + 0.114 * b;
      const int nr = static_cast<int>(std::llround(r + (luma - r) * a));
      const int ng = static_cast<int>(std::llround(g + (luma - g) * a));
      const int nb = static_cast<int>(std::llround(b + (luma - b) * a));
      row[x] = qRgba(std::clamp(nr, 0, 255), std::clamp(ng, 0, 255), std::clamp(nb, 0, 255), alpha);
    }
  }
  return img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

// Soft radial alpha feathering so region art vignettes blend cleanly over the parchment plate.
inline QImage feather_region_vignette(const QImage& src, int target_px) {
  if (src.isNull() || target_px <= 0) return {};
  const int side = std::min(src.width(), src.height());
  QImage sq = src.copy((src.width() - side) / 2, (src.height() - side) / 2, side, side)
                  .scaled(target_px, target_px, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                  .convertToFormat(QImage::Format_ARGB32);

  const double cx = (target_px - 1) * 0.5;
  const double cy = (target_px - 1) * 0.5;
  const double max_r = target_px * 0.49;
  const double inner_r = max_r * 0.42;

  for (int y = 0; y < target_px; ++y) {
    auto* row = reinterpret_cast<QRgb*>(sq.scanLine(y));
    const double dy = static_cast<double>(y) - cy;
    for (int x = 0; x < target_px; ++x) {
      const double dx = static_cast<double>(x) - cx;
      const double dist = std::sqrt(dx * dx + dy * dy);
      double mask = 1.0;
      if (dist >= max_r) {
        mask = 0.0;
      } else if (dist > inner_r) {
        const double t = (dist - inner_r) / (max_r - inner_r);
        // Smoothstep radial fade
        const double s = t * t * (3.0 - 2.0 * t);
        mask = 1.0 - s;
      }
      const QRgb px = row[x];
      const int na = static_cast<int>(std::llround(qAlpha(px) * mask));
      row[x] = qRgba(qRed(px), qGreen(px), qBlue(px), std::clamp(na, 0, 255));
    }
  }
  return sq.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

inline QString default_data_root() {
  if (const char* env = std::getenv("ROGUE_PLAY_DATA"); env && *env) {
    return QString::fromLocal8Bit(env);
  }
  return QDir::homePath() + "/RoguePlay-Data";
}

// Draws one distinct, crisp CPU QPainter architectural icon per BuildingKind (U8f #292).
// Coordinates are normalized to [-1, 1] inside `box` so every glyph stays readable from
// 1.8x (~32 px) through 4x (~52 px). Unknown / null kinds render a bold "?" (Rule 5).
inline void paint_building_kind_icon(QPainter& p, const QRectF& box, BuildingKind kind,
                              const QColor& stroke, const QColor& fill, const QFont& base_font) {
  const double cx = box.center().x();
  const double cy = box.center().y();
  const double r = box.width() * 0.34;
  auto pt = [&](double nx, double ny) -> QPointF { return QPointF(cx + nx * r, cy + ny * r); };

  if (kind == BuildingKind::Unknown) {
    QFont qf = base_font;
    qf.setBold(true);
    qf.setPixelSize(std::max(11, static_cast<int>(std::llround(box.height() * 0.48))));
    p.setFont(qf);
    p.setPen(stroke);
    p.drawText(box, Qt::AlignCenter, "?");
    return;
  }

  const double pen_w = std::clamp(box.width() * 0.052, 1.4, 2.2);
  QPen pen(stroke, pen_w, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
  QPen thin(stroke, std::max(1.0, pen_w * 0.72), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
  p.setPen(pen);
  p.setBrush(fill);

  switch (kind) {
    case BuildingKind::Academy: {
      // Steep academic halls with central belfry spire & flanking gables.
      QPainterPath hall;
      hall.moveTo(pt(-0.92, 0.82));
      hall.lineTo(pt(-0.92, 0.08));
      hall.lineTo(pt(-0.56, -0.26));
      hall.lineTo(pt(-0.28, -0.02));
      hall.lineTo(pt(-0.28, -0.36));
      hall.lineTo(pt(0.0, -1.00));
      hall.lineTo(pt(0.28, -0.36));
      hall.lineTo(pt(0.28, -0.02));
      hall.lineTo(pt(0.56, -0.26));
      hall.lineTo(pt(0.92, 0.08));
      hall.lineTo(pt(0.92, 0.82));
      hall.closeSubpath();
      p.drawPath(hall);
      // Central lancet arch doorway.
      p.setPen(thin);
      p.setBrush(Qt::NoBrush);
      p.drawLine(pt(-1.02, 0.82), pt(1.02, 0.82));
      p.drawRect(QRectF(pt(-0.14, 0.30), pt(0.14, 0.82)));
      break;
    }
    case BuildingKind::Courtyard: {
      // Walled open courtyard with corner piers & central fountain basin.
      p.setBrush(Qt::NoBrush);
      p.drawRoundedRect(QRectF(pt(-0.84, -0.82), pt(0.84, 0.82)), 2.0, 2.0);
      // Corner piers.
      p.setBrush(stroke);
      p.setPen(Qt::NoPen);
      const double ps = r * 0.28;
      for (double sx : {-0.84, 0.84}) {
        for (double sy : {-0.82, 0.82}) {
          const QPointF c = pt(sx, sy);
          p.drawRect(QRectF(c.x() - ps * 0.5, c.y() - ps * 0.5, ps, ps));
        }
      }
      // Central fountain basin & inner droplet.
      p.setPen(pen);
      p.setBrush(fill);
      p.drawEllipse(pt(0.0, 0.0), r * 0.42, r * 0.42);
      p.setBrush(stroke);
      p.setPen(Qt::NoPen);
      p.drawEllipse(pt(0.0, 0.0), r * 0.14, r * 0.14);
      break;
    }
    case BuildingKind::Salon: {
      // Ornate velvet salon arch with twin parted curtain swags & chandelier gem.
      QPainterPath arch;
      arch.moveTo(pt(-0.86, 0.84));
      arch.lineTo(pt(-0.86, -0.20));
      arch.quadTo(pt(-0.86, -0.92), pt(0.0, -0.92));
      arch.quadTo(pt(0.86, -0.92), pt(0.86, -0.20));
      arch.lineTo(pt(0.86, 0.84));
      p.drawPath(arch);
      // Parted velvet drapery swags left & right.
      p.setBrush(Qt::NoBrush);
      QPainterPath left_drape;
      left_drape.moveTo(pt(0.0, -0.88));
      left_drape.quadTo(pt(-0.18, -0.18), pt(-0.82, 0.08));
      left_drape.quadTo(pt(-0.56, 0.42), pt(-0.62, 0.84));
      p.drawPath(left_drape);
      QPainterPath right_drape;
      right_drape.moveTo(pt(0.0, -0.88));
      right_drape.quadTo(pt(0.18, -0.18), pt(0.82, 0.08));
      right_drape.quadTo(pt(0.56, 0.42), pt(0.62, 0.84));
      p.drawPath(right_drape);
      // Hanging chandelier diamond.
      p.setPen(thin);
      p.drawLine(pt(0.0, -0.88), pt(0.0, -0.32));
      p.setBrush(stroke);
      p.drawPath(diamond_path(cx, cy - 0.16 * r, r * 0.20));
      break;
    }
    case BuildingKind::Gallery: {
      // Vaulted glass-and-steel conservatory exam hall dome.
      QPainterPath dome;
      dome.moveTo(pt(-0.92, 0.82));
      dome.lineTo(pt(-0.92, 0.08));
      dome.cubicTo(pt(-0.92, -0.96), pt(0.92, -0.96), pt(0.92, 0.08));
      dome.lineTo(pt(0.92, 0.82));
      dome.closeSubpath();
      p.drawPath(dome);
      // Steel ribs & horizontal transom bar.
      p.setPen(thin);
      p.setBrush(Qt::NoBrush);
      p.drawLine(pt(-0.92, 0.12), pt(0.92, 0.12));
      p.drawLine(pt(0.0, -0.72), pt(0.0, 0.82));
      QPainterPath rib_l;
      rib_l.moveTo(pt(-0.46, 0.82));
      rib_l.lineTo(pt(-0.46, 0.12));
      rib_l.quadTo(pt(-0.42, -0.46), pt(0.0, -0.72));
      p.drawPath(rib_l);
      QPainterPath rib_r;
      rib_r.moveTo(pt(0.46, 0.82));
      rib_r.lineTo(pt(0.46, 0.12));
      rib_r.quadTo(pt(0.42, -0.46), pt(0.0, -0.72));
      p.drawPath(rib_r);
      break;
    }
    case BuildingKind::Compound: {
      // Fortified walled base with twin flanking crenellated towers & central gate.
      QPainterPath fort;
      fort.moveTo(pt(-0.94, 0.82));
      fort.lineTo(pt(-0.94, -0.64));
      fort.lineTo(pt(-0.46, -0.64));
      fort.lineTo(pt(-0.46, -0.18));
      fort.lineTo(pt(0.46, -0.18));
      fort.lineTo(pt(0.46, -0.64));
      fort.lineTo(pt(0.94, -0.64));
      fort.lineTo(pt(0.94, 0.82));
      fort.closeSubpath();
      p.drawPath(fort);
      // Battlement merlons & gate arch.
      p.setPen(thin);
      p.drawLine(pt(-0.94, -0.64), pt(-0.94, -0.84));
      p.drawLine(pt(-0.70, -0.64), pt(-0.70, -0.84));
      p.drawLine(pt(-0.46, -0.64), pt(-0.46, -0.84));
      p.drawLine(pt(0.46, -0.64), pt(0.46, -0.84));
      p.drawLine(pt(0.70, -0.64), pt(0.70, -0.84));
      p.drawLine(pt(0.94, -0.64), pt(0.94, -0.84));
      QPainterPath gate;
      gate.moveTo(pt(-0.22, 0.82));
      gate.lineTo(pt(-0.22, 0.30));
      gate.quadTo(pt(0.0, 0.06), pt(0.22, 0.30));
      gate.lineTo(pt(0.22, 0.82));
      p.drawPath(gate);
      break;
    }
    case BuildingKind::Hall: {
      // Sparring arena: crossed duelling blades inside octagonal training ring.
      QPainterPath ring;
      ring.moveTo(pt(-0.46, -0.86));
      ring.lineTo(pt(0.46, -0.86));
      ring.lineTo(pt(0.92, -0.38));
      ring.lineTo(pt(0.92, 0.38));
      ring.lineTo(pt(0.46, 0.86));
      ring.lineTo(pt(-0.46, 0.86));
      ring.lineTo(pt(-0.92, 0.38));
      ring.lineTo(pt(-0.92, -0.38));
      ring.closeSubpath();
      p.setPen(thin);
      p.drawPath(ring);
      // Crossed blades + crossguards.
      p.setPen(pen);
      p.drawLine(pt(-0.56, 0.56), pt(0.56, -0.56));
      p.drawLine(pt(0.56, 0.56), pt(-0.56, -0.56));
      p.drawLine(pt(-0.56, 0.22), pt(-0.22, 0.56));
      p.drawLine(pt(0.56, 0.22), pt(0.22, 0.56));
      break;
    }
    case BuildingKind::Ruins: {
      // Broken masonry wall, fractured columns & fallen rubble.
      QPainterPath ruin;
      ruin.moveTo(pt(-0.92, 0.78));
      ruin.lineTo(pt(-0.92, -0.78));
      ruin.lineTo(pt(-0.56, -0.78));
      ruin.lineTo(pt(-0.56, -0.18));
      ruin.lineTo(pt(-0.14, -0.44));
      ruin.lineTo(pt(0.14, 0.06));
      ruin.lineTo(pt(0.44, -0.22));
      ruin.lineTo(pt(0.44, 0.78));
      ruin.closeSubpath();
      p.drawPath(ruin);
      // Snapped right pillar & rubble blocks.
      p.drawRect(QRectF(pt(0.62, 0.14), pt(0.92, 0.78)));
      p.setPen(thin);
      p.drawLine(pt(-1.02, 0.78), pt(1.02, 0.78));
      p.drawLine(pt(0.58, 0.06), pt(0.94, 0.22));
      break;
    }
    case BuildingKind::Spires: {
      // Trio of slender gothic needle spires (center tallest, left needle slightly fractured).
      QPainterPath s_mid;
      s_mid.moveTo(pt(-0.26, 0.84));
      s_mid.lineTo(pt(0.0, -1.00));
      s_mid.lineTo(pt(0.26, 0.84));
      s_mid.closeSubpath();
      p.drawPath(s_mid);

      QPainterPath s_left;
      s_left.moveTo(pt(-0.88, 0.84));
      s_left.lineTo(pt(-0.62, -0.56));
      s_left.lineTo(pt(-0.46, -0.36));
      s_left.lineTo(pt(-0.34, 0.84));
      s_left.closeSubpath();
      p.drawPath(s_left);

      QPainterPath s_right;
      s_right.moveTo(pt(0.34, 0.84));
      s_right.lineTo(pt(0.60, -0.68));
      s_right.lineTo(pt(0.88, 0.84));
      s_right.closeSubpath();
      p.drawPath(s_right);

      p.setPen(thin);
      p.drawLine(pt(-0.98, 0.84), pt(0.98, 0.84));
      break;
    }
    case BuildingKind::ShrineGate: {
      // Classic curved-eave Japanese torii gate (kasagi, nuki, twin pillars, center strut).
      p.setBrush(Qt::NoBrush);
      QPainterPath kasagi;
      kasagi.moveTo(pt(-1.00, -0.78));
      kasagi.quadTo(pt(0.0, -0.44), pt(1.00, -0.78));
      p.drawPath(kasagi);
      // Secondary horizontal tie beam (nuki).
      p.drawLine(pt(-0.84, -0.26), pt(0.84, -0.26));
      // Twin splayed pillars (hashira).
      p.drawLine(pt(-0.54, -0.58), pt(-0.64, 0.86));
      p.drawLine(pt(0.54, -0.58), pt(0.64, 0.86));
      // Center tablet strut (gakuzuka).
      p.setPen(thin);
      p.drawLine(pt(0.0, -0.58), pt(0.0, -0.26));
      // Pillar base plinths.
      p.drawLine(pt(-0.80, 0.86), pt(-0.48, 0.86));
      p.drawLine(pt(0.48, 0.86), pt(0.80, 0.86));
      break;
    }
    case BuildingKind::HarbourTown: {
      // Twin stepped coastal houses above a jetty pier and wavy sea line.
      QPainterPath h1;
      h1.moveTo(pt(-0.88, 0.34));
      h1.lineTo(pt(-0.88, -0.24));
      h1.lineTo(pt(-0.46, -0.68));
      h1.lineTo(pt(-0.04, -0.24));
      h1.lineTo(pt(-0.04, 0.34));
      h1.closeSubpath();
      p.drawPath(h1);

      QPainterPath h2;
      h2.moveTo(pt(-0.04, 0.34));
      h2.lineTo(pt(-0.04, -0.06));
      h2.lineTo(pt(0.32, -0.42));
      h2.lineTo(pt(0.68, -0.06));
      h2.lineTo(pt(0.68, 0.34));
      h2.closeSubpath();
      p.drawPath(h2);

      // Jetty pier & sea wave.
      p.setBrush(Qt::NoBrush);
      p.drawLine(pt(-0.98, 0.36), pt(0.98, 0.36));
      p.setPen(thin);
      p.drawLine(pt(0.86, 0.36), pt(0.86, 0.62));
      QPainterPath wave;
      wave.moveTo(pt(-0.94, 0.76));
      wave.quadTo(pt(-0.48, 0.56), pt(0.0, 0.76));
      wave.quadTo(pt(0.48, 0.96), pt(0.94, 0.74));
      p.drawPath(wave);
      break;
    }
    case BuildingKind::Temple: {
      // Tiered roof pagoda/shrine with upturned eaves & finial spire.
      p.setBrush(fill);
      QPainterPath upper_roof;
      upper_roof.moveTo(pt(-0.76, -0.22));
      upper_roof.quadTo(pt(-0.28, -0.44), pt(0.0, -0.78));
      upper_roof.quadTo(pt(0.28, -0.44), pt(0.76, -0.22));
      upper_roof.closeSubpath();
      p.drawPath(upper_roof);

      QPainterPath lower_roof;
      lower_roof.moveTo(pt(-0.98, 0.26));
      lower_roof.quadTo(pt(-0.48, 0.08), pt(-0.42, -0.22));
      lower_roof.lineTo(pt(0.42, -0.22));
      lower_roof.quadTo(pt(0.48, 0.08), pt(0.98, 0.26));
      lower_roof.closeSubpath();
      p.drawPath(lower_roof);

      // Sanctuary hall base + finial spire.
      p.drawRect(QRectF(pt(-0.56, 0.26), pt(0.56, 0.82)));
      p.setPen(thin);
      p.drawLine(pt(0.0, -0.78), pt(0.0, -1.00));
      p.drawLine(pt(-0.82, 0.82), pt(0.82, 0.82));
      break;
    }
    case BuildingKind::Citadel: {
      // Broad fortified citadel keep crowned by a grand central dome & twin turrets.
      QPainterPath dome;
      dome.moveTo(pt(-0.48, -0.14));
      dome.cubicTo(pt(-0.48, -0.92), pt(0.48, -0.92), pt(0.48, -0.14));
      dome.closeSubpath();
      p.drawPath(dome);

      QPainterPath keep;
      keep.moveTo(pt(-0.94, 0.84));
      keep.lineTo(pt(-0.94, -0.46));
      keep.lineTo(pt(-0.58, -0.46));
      keep.lineTo(pt(-0.58, -0.14));
      keep.lineTo(pt(0.58, -0.14));
      keep.lineTo(pt(0.58, -0.46));
      keep.lineTo(pt(0.94, -0.46));
      keep.lineTo(pt(0.94, 0.84));
      keep.closeSubpath();
      p.drawPath(keep);

      p.setPen(thin);
      p.drawLine(pt(0.0, -0.76), pt(0.0, -1.00));
      p.drawLine(pt(-0.94, 0.34), pt(0.94, 0.34));
      break;
    }
    case BuildingKind::Villa: {
      // Classical terraced alchemist villa with colonnade portico & dome cupola.
      QPainterPath cupola;
      cupola.moveTo(pt(-0.38, -0.34));
      cupola.quadTo(pt(0.0, -1.02), pt(0.38, -0.34));
      cupola.closeSubpath();
      p.drawPath(cupola);

      // Pediment & portico body.
      QPainterPath roof;
      roof.moveTo(pt(-0.96, -0.04));
      roof.lineTo(pt(-0.62, -0.34));
      roof.lineTo(pt(0.62, -0.34));
      roof.lineTo(pt(0.96, -0.04));
      roof.closeSubpath();
      p.drawPath(roof);

      p.setBrush(Qt::NoBrush);
      p.drawLine(pt(-0.94, 0.82), pt(0.94, 0.82));
      p.drawLine(pt(-0.76, -0.04), pt(-0.76, 0.82));
      p.drawLine(pt(-0.26, -0.04), pt(-0.26, 0.82));
      p.drawLine(pt(0.26, -0.04), pt(0.26, 0.82));
      p.drawLine(pt(0.76, -0.04), pt(0.76, 0.82));
      break;
    }
    case BuildingKind::Unknown:
      break;
  }
}

}  // namespace detail_atlas_map_widget

using namespace detail_atlas_map_widget;

}  // namespace rp::dashboard::atlas
