// AtlasSceneViewport sky/grid backdrop, compass pill and hover pill.
#include "scene_viewport.hpp"

#include <QApplication>
#include <QClipboard>
#include <QDebug>
#include <QFontMetrics>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QPainter>
#include <QPen>
#include <QPointer>
#include <QPolygonF>
#include <QPushButton>
#include <QResizeEvent>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <limits>

#include "screens/atlas/buildings/atlas_building_model.hpp"

namespace rp::dashboard::atlas_scene {

namespace {

namespace ab = rp::dashboard::atlas_buildings;

}  // namespace

void AtlasSceneViewport::paint_backdrop(QPainter& p, double w, double h, double focal) const {
  // Estimate horizon screen Y from camera forward pitch.
  const Vec3 fwd = camera_.forward_vector();
  const double horiz_len = std::max(1e-4, std::hypot(fwd.x, fwd.z));
  const double pitch_tan = fwd.y / horiz_len;
  const double horizon_y = std::clamp(h * 0.5 + pitch_tan * focal, -h * 0.5, h * 1.5);

  // 1. Dusk sky: indigo zenith to a warm horizon band (matches the GLB key light).
  QLinearGradient sky(0.0, 0.0, 0.0, std::max(1.0, horizon_y));
  sky.setColorAt(0.0, QColor(16, 20, 44));
  sky.setColorAt(0.55, QColor(52, 48, 86));
  sky.setColorAt(0.85, QColor(132, 86, 96));
  sky.setColorAt(1.0, QColor(214, 132, 88));
  p.fillRect(QRectF(0.0, 0.0, w, std::max(0.0, horizon_y)), sky);

  // 2. Blank ground plane gradient.
  QLinearGradient ground(0.0, std::max(0.0, horizon_y), 0.0, h);
  ground.setColorAt(0.0, QColor(66, 56, 66));
  ground.setColorAt(0.25, QColor(34, 33, 42));
  ground.setColorAt(1.0, QColor(16, 18, 24));
  p.fillRect(QRectF(0.0, std::max(0.0, horizon_y), w, std::max(0.0, h - horizon_y)), ground);

  // 3. Perspective 3D ground grid, centred on the camera's ground focus (snapped to the 20 m
  // major lines) and wide enough for real-size buildings framed from up to 100 m away.
  const double minor_step = 4.0;
  const int major_every = 5;  // 20m major lines
  const Vec3 focus = camera_.mode == CameraMode::Orbit ? camera_.target : camera_.eye_position();
  const double grid_half =
      std::clamp(std::ceil(camera_.distance * 1.6 / 20.0) * 20.0, 80.0, 200.0);
  const int count = static_cast<int>(grid_half / minor_step);
  const int cx_idx = static_cast<int>(std::lround(focus.x / 20.0)) * major_every;
  const int cz_idx = static_cast<int>(std::lround(focus.z / 20.0)) * major_every;

  auto draw_line = [&](const Vec3& a, const Vec3& b, const QPen& pen) {
    ProjectedPoint pa;
    ProjectedPoint pb;
    if (camera_.project_segment(a, b, w, h, pa, pb)) {
      p.setPen(pen);
      p.drawLine(QPointF(pa.x, pa.y), QPointF(pb.x, pb.y));
    }
  };

  const QPen minor_pen(QColor(72, 92, 118, 95), 1.0);
  const QPen major_pen(QColor(118, 152, 192, 155), 1.3);
  const QPen axis_x_pen(QColor(239, 108, 108, 210), 1.8);  // East (+X)
  const QPen axis_z_pen(QColor(96, 179, 255, 210), 1.8);   // North (-Z)

  const double x0 = static_cast<double>(cx_idx) * minor_step;
  const double z0 = static_cast<double>(cz_idx) * minor_step;
  for (int i = -count; i <= count; ++i) {
    // Lines of constant X (running north-south), then lines of constant Z.
    const int xi = cx_idx + i;
    const int zi = cz_idx + i;
    const double x = static_cast<double>(xi) * minor_step;
    const double z = static_cast<double>(zi) * minor_step;
    const QPen& pen_x = xi == 0 ? axis_z_pen : (xi % major_every == 0 ? major_pen : minor_pen);
    const QPen& pen_z = zi == 0 ? axis_x_pen : (zi % major_every == 0 ? major_pen : minor_pen);
    draw_line({x, 0.0, z0 - grid_half}, {x, 0.0, z0 + grid_half}, pen_x);
    draw_line({x0 - grid_half, 0.0, z}, {x0 + grid_half, 0.0, z}, pen_z);
  }

  // Horizon hairline.
  if (horizon_y >= 0.0 && horizon_y <= h) {
    p.setPen(QPen(QColor(168, 200, 232, 110), 1.0));
    p.drawLine(QPointF(0.0, horizon_y), QPointF(w, horizon_y));
  }
}

void AtlasSceneViewport::paint_compass_pill(QPainter& p, double w) const {
  const QString heading = QString::fromStdString(format_compass_heading(camera_.yaw_deg));
  p.save();
  QFont f = p.font();
  f.setFamily(QStringLiteral("monospace"));
  f.setPointSize(9);
  f.setWeight(QFont::DemiBold);
  p.setFont(f);
  const QFontMetrics fm(f);

  const double dial_d = 16.0;
  const double pad_x = 9.0;
  const double gap = 7.0;
  const double text_w = static_cast<double>(fm.horizontalAdvance(heading));
  const double pill_w = pad_x + dial_d + gap + text_w + pad_x;
  const double pill_h = std::max(26.0, static_cast<double>(fm.height()) + 10.0);

  const double top_y = (top_bar_ && top_bar_->height() > 0)
                           ? static_cast<double>(top_bar_->geometry().bottom()) + 8.0
                           : 52.0;
  const QRectF pill(w - pill_w - 10.0, top_y, pill_w, pill_h);

  p.setBrush(QColor(24, 17, 13, 218));
  p.setPen(QPen(QColor(78, 55, 41, 230), 1.0));
  p.drawRoundedRect(pill, 7.0, 7.0);

  // Miniature compass dial with north needle rotated relative to camera yaw.
  const QPointF dial_c(pill.left() + pad_x + dial_d * 0.5, pill.center().y());
  p.setBrush(QColor(34, 24, 18, 220));
  p.setPen(QPen(QColor(140, 106, 74, 200), 1.0));
  p.drawEllipse(dial_c, dial_d * 0.5, dial_d * 0.5);

  p.save();
  p.translate(dial_c);
  p.rotate(-normalize_heading_deg(camera_.yaw_deg));
  QPolygonF north_tip;
  north_tip << QPointF(0.0, -5.8) << QPointF(2.5, 0.4) << QPointF(-2.5, 0.4);
  p.setPen(Qt::NoPen);
  p.setBrush(QColor(246, 211, 123));
  p.drawPolygon(north_tip);
  QPolygonF south_tail;
  south_tail << QPointF(0.0, 5.2) << QPointF(2.0, 0.4) << QPointF(-2.0, 0.4);
  p.setBrush(QColor(130, 102, 82));
  p.drawPolygon(south_tail);
  p.restore();

  const QRectF text_rect(pill.left() + pad_x + dial_d + gap, pill.top(), text_w + 2.0, pill_h);
  p.setPen(QColor(240, 226, 208));
  p.drawText(text_rect, Qt::AlignVCenter | Qt::AlignLeft, heading);
  p.restore();
}

void AtlasSceneViewport::paint_hover_pill(QPainter& p, double w, double h) const {
  if (hovered_site_id_.isEmpty()) return;
  const std::string want = hovered_site_id_.toStdString();
  const BuildingScreenHit* hit = nullptr;
  for (const auto& bh : building_hits_) {
    if (bh.site_index < sites_.size() && sites_[bh.site_index].id == want) {
      hit = &bh;
      break;
    }
  }
  if (!hit) return;

  const BuildingSite& site = sites_[hit->site_index];
  const SiteModel* sm = (hit->site_index < site_models_.size()) ? &site_models_[hit->site_index] : nullptr;

  const QString title = site.title.empty() ? QString::fromStdString(site.id)
                                           : QString::fromStdString(site.title);
  const QString id_q = QString::fromStdString(site.id);
  QString line1 = title;
  if (!id_q.isEmpty() && title.compare(id_q, Qt::CaseInsensitive) != 0) {
    line1 += QStringLiteral("  [%1]").arg(id_q);
  }

  QStringList parts;
  if (!site.kind.empty()) parts << QString::fromStdString(site.kind);
  if (sm && sm->mesh_ok && hit->lod_level >= 0) {
    parts << QStringLiteral("LOD%1").arg(hit->lod_level);
    if (hit->triangles > 0) {
      parts << QStringLiteral("%1 tris").arg(hit->triangles);
    }
    const std::string prov = ab::provenance_label(sm->provenance);
    if (!prov.empty()) parts << QString::fromStdString(prov);
  } else {
    parts << QStringLiteral("Box");
    QString src = QString::fromStdString(footprint_source_id(site.footprint_source));
    if (sm && sm->unreadable) {
      src += QStringLiteral(" (unreadable)");
    } else if (sm && sm->rejected) {
      src += QStringLiteral(" (too big)");
    }
    parts << src;
  }
  const QString line2 = parts.join(QStringLiteral(" · "));

  p.save();
  QFont f1 = p.font();
  f1.setPointSize(9);
  f1.setWeight(QFont::DemiBold);
  QFont f2 = p.font();
  f2.setFamily(QStringLiteral("monospace"));
  f2.setPointSize(8);

  const QFontMetrics fm1(f1);
  const QFontMetrics fm2(f2);
  const double pad_x = 10.0;
  const double pad_y = 6.0;
  const double gap_y = 3.0;
  const double pill_w =
      std::max(static_cast<double>(fm1.horizontalAdvance(line1)),
               static_cast<double>(fm2.horizontalAdvance(line2))) +
      pad_x * 2.0;
  const double pill_h = static_cast<double>(fm1.height() + fm2.height()) + gap_y + pad_y * 2.0;

  const double top_min = (top_bar_ && top_bar_->height() > 0)
                             ? static_cast<double>(top_bar_->geometry().bottom()) + 8.0
                             : 52.0;
  const double bottom_reserve =
      (hud_label_ && hud_visible_ && !hud_label_->isHidden() && hud_label_->height() > 0)
          ? static_cast<double>(hud_label_->height()) + 16.0
          : 12.0;

  double px = hit->rect.center().x() - pill_w * 0.5;
  double py = hit->rect.top() - pill_h - 12.0;
  if (py < top_min) {
    py = std::min(hit->rect.bottom() + 10.0, h - bottom_reserve - pill_h);
  }
  px = std::clamp(px, 12.0, std::max(12.0, w - pill_w - 12.0));
  py = std::clamp(py, top_min, std::max(top_min, h - bottom_reserve - pill_h));

  const QRectF pill(px, py, pill_w, pill_h);
  p.setBrush(QColor(24, 17, 13, 234));
  p.setPen(QPen(QColor(229, 178, 84, 225), 1.1));
  p.drawRoundedRect(pill, 6.0, 6.0);

  p.setFont(f1);
  p.setPen(QColor(251, 226, 161));
  const QRectF r1(pill.left() + pad_x, pill.top() + pad_y, pill.width() - pad_x * 2.0,
                  static_cast<double>(fm1.height()));
  p.drawText(r1, Qt::AlignLeft | Qt::AlignVCenter, line1);

  p.setFont(f2);
  p.setPen(QColor(224, 206, 186));
  const QRectF r2(pill.left() + pad_x, r1.bottom() + gap_y, pill.width() - pad_x * 2.0,
                  static_cast<double>(fm2.height()));
  p.drawText(r2, Qt::AlignLeft | Qt::AlignVCenter, line2);
  p.restore();
}

}  // namespace rp::dashboard::atlas_scene
