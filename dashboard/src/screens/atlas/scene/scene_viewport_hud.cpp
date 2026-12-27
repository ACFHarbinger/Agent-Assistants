// AtlasSceneViewport HUD text, focus controls, selection and hit testing.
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

#include "screens/atlas/common/atlas_style.hpp"
#include "scene_viewport_detail.hpp"

namespace rp::dashboard::atlas_scene {

namespace {

using namespace detail_scene_viewport;

}  // namespace

QString AtlasSceneViewport::hud_text(int max_line_px) const {
  const bool is_walk = (camera_.mode == CameraMode::Walk);
  const Vec3 eye = camera_.eye_position();
  const LodDescriptor lod = lod_for_level(detail_level_, entry_zoom_, thresholds_);
  int lod_counts[3] = {0, 0, 0};
  for (int c : current_lod_choices()) {
    if (c >= 0 && c < 3) ++lod_counts[c];
  }
  const int glb = glb_building_count();
  QString models = QStringLiteral("%1 GLB").arg(glb);
  if (glb > 0) {
    models += QStringLiteral(" (LOD0 %1 · LOD1 %2 · LOD2 %3)")
                  .arg(lod_counts[0])
                  .arg(lod_counts[1])
                  .arg(lod_counts[2]);
  }
  const int boxes = placed_building_count() - glb;
  if (boxes > 0) models += QStringLiteral(" · %1 box").arg(boxes);
  {
    int with_plot = 0;
    for (const auto& sp : site_plots_) with_plot += sp.has_plot ? 1 : 0;
    if (with_plot > 0) {
      PlotStreamPlan plan;
      const auto tiers = plot_frame(&plan);
      int n[3] = {0, 0, 0};
      for (std::size_t i = 0; i < tiers.size() && i < site_plots_.size(); ++i) {
        if (site_plots_[i].ok) ++n[static_cast<int>(tiers[i])];
      }
      models += QStringLiteral(" · plots %1 full · %2 landmark · %3 billboard")
                    .arg(n[2]).arg(n[1]).arg(n[0]);
      const int fb = plot_ground_fallback_count();
      if (fb > 0) models += QStringLiteral(" · %1 ground fallback").arg(fb);
      models += QStringLiteral(" · %1k/%2k tris")
                    .arg(plan.triangles / 1000)
                    .arg(kPlotTriangleBudget / 1000);
    }
  }
  // Line 3: where the footprints came from, then the overlap report (the on-screen signal
  // that replaced shrink-to-fit). Listed pairs drop to "+N more" until the line fits.
  const QString sources =
      QString::fromStdString(describe_footprint_sources(count_footprint_sources(sites_)));
  const int rejected = rejected_model_count();
  const int unreadable = unreadable_model_count();
  QString problems;
  if (rejected > 0) problems += QStringLiteral(" · %1 model too big (box)").arg(rejected);
  if (unreadable > 0) problems += QStringLiteral(" · %1 model unreadable (box)").arg(unreadable);
  QString layout = sources + problems;
  if (!overlaps_.empty()) {
    hud_label_->ensurePolished();  // the style sheet sets the HUD font
    const QFontMetrics fm(hud_label_->font());
    for (std::size_t listed = std::max<std::size_t>(overlaps_.size(), 1);; --listed) {
      layout = sources + problems;
      layout += QStringLiteral(" · ") + QString::fromStdString(describe_overlaps(overlaps_, listed));
      if (max_line_px <= 0 || listed <= 1 || fm.horizontalAdvance(layout) <= max_line_px) break;
    }
    if (max_line_px > 0 && fm.horizontalAdvance(layout) > max_line_px) {
      // Still too long with one pair: drop the source counts, keep the pair and its depth.
      layout = QString::fromStdString(describe_overlaps(overlaps_, 1));
    }
  }
  // A line of its own, so a long overlap list cannot push it out.
  if (!lod_rule_.error.empty()) {
    QString line = QString::fromStdString(lod_rule_.file.filename().string() + ": " + lod_rule_.error) +
                   QStringLiteral(" · built-in LOD distances used");
    if (max_line_px > 0) {
      hud_label_->ensurePolished();
      line = QFontMetrics(hud_label_->font()).elidedText(line, Qt::ElideRight, max_line_px);
    }
    layout += QLatin1Char('\n') + line;
  }
  return QStringLiteral("Street scene · %1 bldgs · %2 · %3 props · %4\n"
                        "eye(%5, %6, %7) · yaw %8° pitch %9° · "
                        "WASD · Drag: %10 · [ ]: focus · F: all · I: HUD · Tab · Esc\n%11")
      .arg(placed_building_count())
      .arg(models, QString::number(static_cast<int>(surroundings_.size())),
           QString::fromStdString(lod.label),
           QString::number(eye.x, 'f', 1),
           QString::number(eye.y, 'f', 1),
           QString::number(eye.z, 'f', 1),
           QString::number(camera_.yaw_deg, 'f', 0),
           QString::number(camera_.pitch_deg, 'f', 0),
           is_walk ? QStringLiteral("look") : QStringLiteral("orbit"),
           layout);
}

int AtlasSceneViewport::hud_line_budget_px() const {
  // Viewport width less the outer layout margins (10 + 10) and the label's padding and
  // border (8 + 8 + 1 + 1), with a little slack.
  return std::max(120, width() - 44);
}

void AtlasSceneViewport::update_hud_labels() {
  const bool is_walk = (camera_.mode == CameraMode::Walk);
  mode_btn_->setText(is_walk ? QStringLiteral("Mode: Walk") : QStringLiteral("Mode: Orbit"));
  hud_label_->setText(hud_text(hud_line_budget_px()));
  hud_label_->setMaximumWidth(std::max(120, width() - 20));
}

void AtlasSceneViewport::update_focus_controls() {
  const bool has_buildings = placed_building_count() > 0;
  if (focus_prev_btn_) focus_prev_btn_->setVisible(has_buildings);
  if (focus_btn_) {
    focus_btn_->setVisible(has_buildings);
    if (!has_buildings) {
      focus_btn_->setText(QStringLiteral("Focus"));
      set_overlay_style(focus_btn_, QString());
    } else if (!selected_site_id_.isEmpty()) {
      QString label = selected_site_id_;
      const std::string want = selected_site_id_.toStdString();
      for (const auto& s : sites_) {
        if (s.placed && s.id == want && !s.title.empty()) {
          label = QString::fromStdString(s.title);
          break;
        }
      }
      if (label.size() > 18) label = label.left(17) + QStringLiteral("…");
      focus_btn_->setText(QStringLiteral("Focus: %1").arg(label));
      set_overlay_style(focus_btn_, active_pill_style());
    } else {
      focus_btn_->setText(QStringLiteral("Focus"));
      set_overlay_style(focus_btn_, QString());
    }
  }
  if (focus_next_btn_) focus_next_btn_->setVisible(has_buildings);
}

void AtlasSceneViewport::update_hud_toggle_style() {
  if (!hud_btn_) return;
  set_overlay_style(hud_btn_, hud_visible_ ? active_pill_style() : muted_toggle_style());
}

void AtlasSceneViewport::prune_selection_and_hover() {
  building_hits_.clear();
  hovered_site_id_.clear();
  if (!selected_site_id_.isEmpty()) {
    const std::string want = selected_site_id_.toStdString();
    bool found = false;
    for (const auto& s : sites_) {
      if (s.placed && s.id == want) {
        found = true;
        break;
      }
    }
    if (!found) selected_site_id_.clear();
  }
}

void AtlasSceneViewport::set_hud_visible(bool visible) {
  if (hud_visible_ == visible && hud_label_ && !hud_label_->isHidden() == visible) return;
  hud_visible_ = visible;
  if (hud_label_) hud_label_->setVisible(visible);
  update_hud_toggle_style();
  update();
}

bool AtlasSceneViewport::focus_site(const std::string& site_id) {
  const BuildingSite* target_site = nullptr;
  for (const auto& s : sites_) {
    if (s.placed && s.id == site_id) {
      target_site = &s;
      break;
    }
  }
  if (!target_site) return false;
  const double aspect = (width() > 1 && height() > 1)
                            ? static_cast<double>(width()) / static_cast<double>(height())
                            : 1.6;
  const SceneFraming framing =
      frame_site(*target_site, camera_.fov_y_deg, aspect, camera_.yaw_deg);
  const bool mode_changed = (camera_.mode != CameraMode::Orbit);
  camera_.mode = CameraMode::Orbit;
  apply_framing(framing);
  selected_site_id_ = QString::fromStdString(target_site->id);
  update_focus_controls();
  update_hud_labels();
  if (mode_changed) {
    emit camera_mode_changed(static_cast<int>(camera_.mode));
  }
  emit building_selected(selected_site_id_);
  update();
  return true;
}

bool AtlasSceneViewport::cycle_focused_site(int delta) {
  const int idx = next_placed_site_index(sites_, selected_site_id_.toStdString(), delta);
  if (idx < 0 || static_cast<std::size_t>(idx) >= sites_.size()) return false;
  return focus_site(sites_[static_cast<std::size_t>(idx)].id);
}

int AtlasSceneViewport::hit_test_building(const QPointF& pos) const {
  if (top_bar_ && !top_bar_->isHidden() && top_bar_->geometry().contains(pos.toPoint())) {
    return -1;
  }
  if (hud_label_ && hud_visible_ && !hud_label_->isHidden() &&
      hud_label_->geometry().contains(pos.toPoint())) {
    return -1;
  }
  if (!building_hits_.empty()) {
    for (auto it = building_hits_.rbegin(); it != building_hits_.rend(); ++it) {
      if (it->site_index >= sites_.size() || !sites_[it->site_index].placed) continue;
      if (it->rect.adjusted(-3.0, -3.0, 3.0, 3.0).contains(pos)) {
        return static_cast<int>(it->site_index);
      }
    }
    return -1;
  }
  // Fallback before the first paintEvent: project placed footprint boxes in painter order.
  const double w = static_cast<double>(width());
  const double h = static_cast<double>(height());
  if (w <= 1.0 || h <= 1.0) return -1;
  std::vector<std::size_t> placed_idx;
  std::vector<Aabb2> boxes;
  for (std::size_t i = 0; i < sites_.size(); ++i) {
    if (!sites_[i].placed) continue;
    placed_idx.push_back(i);
    boxes.push_back(site_aabb(sites_[i]));
  }
  if (placed_idx.empty()) return -1;
  const Vec3 eye = camera_.eye_position();
  const std::vector<std::size_t> order = painter_order(boxes, eye.x, eye.z);
  for (auto it = order.rbegin(); it != order.rend(); ++it) {
    const std::size_t si = placed_idx[*it];
    const BuildingSite& s = sites_[si];
    const Aabb2 b = boxes[*it];
    const double top_y = std::max(1.0, s.footprint.height_m);
    double min_x = std::numeric_limits<double>::infinity();
    double min_y = std::numeric_limits<double>::infinity();
    double max_x = -std::numeric_limits<double>::infinity();
    double max_y = -std::numeric_limits<double>::infinity();
    bool any = false;
    for (double x : {b.min_x, b.max_x}) {
      for (double y : {0.0, top_y}) {
        for (double z : {b.min_z, b.max_z}) {
          const ProjectedPoint pp = camera_.project({x, y, z}, w, h);
          if (!pp.visible) continue;
          min_x = std::min(min_x, pp.x);
          min_y = std::min(min_y, pp.y);
          max_x = std::max(max_x, pp.x);
          max_y = std::max(max_y, pp.y);
          any = true;
        }
      }
    }
    if (!any) continue;
    const QRectF r = QRectF(QPointF(min_x, min_y), QPointF(max_x, max_y))
                         .normalized()
                         .intersected(QRectF(0.0, 0.0, w, h));
    if (!r.isEmpty() && r.adjusted(-3.0, -3.0, 3.0, 3.0).contains(pos)) {
      return static_cast<int>(si);
    }
  }
  return -1;
}

}  // namespace rp::dashboard::atlas_scene
