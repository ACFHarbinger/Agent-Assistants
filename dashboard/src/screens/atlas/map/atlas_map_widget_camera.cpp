#include "atlas_map_widget.hpp"

#include "atlas_map_widget_detail.hpp"

#include <QLabel>
#include <QLayout>
#include <QTimer>
#include <QToolButton>
#include <QVariantAnimation>
#include <QFrame>

#include <algorithm>
#include <cmath>

namespace rp::dashboard::atlas {

// ---------------------------------------------------------------------------
// Camera, navigation & interruptible animations (U0 §2)
// ---------------------------------------------------------------------------

void AtlasMapWidget::animate_view_to(const MapView& target, bool allow_animation) {
  const bool same = std::fabs(view_.zoom - target.zoom) < 1e-4 &&
                    std::fabs(view_.pan_x - target.pan_x) < 0.5 &&
                    std::fabs(view_.pan_y - target.pan_y) < 0.5;
  const bool should_anim = allow_animation && animations_enabled_ && has_fitted_once_ &&
                           !nudge_mode_ && !same && isVisible();
  if (!should_anim) {
    cancel_fly_animation();
    view_ = target;
    has_fitted_once_ = true;
    rebuild_layout(/*trigger_cluster_anim=*/allow_animation && animations_enabled_ && !nudge_mode_);
    update_zoom_level_and_lod(/*allow_scene_enter=*/false);
    update_hud_label();
    update();
    emit view_changed(view_.zoom, view_.pan_x, view_.pan_y);
    return;
  }

  fly_anim_->stop();
  fly_start_view_ = view_;
  fly_target_view_ = target;
  fly_anim_->setDuration(kFlyToAnimMs);
  fly_anim_->start();
}

void AtlasMapWidget::cancel_fly_animation() {
  if (fly_anim_ && fly_anim_->state() == QAbstractAnimation::Running) {
    fly_anim_->stop();
  }
}

void AtlasMapWidget::start_hover_animation(bool showing) {
  if (!hover_anim_) return;
  hover_anim_->stop();
  if (!showing) {
    hover_anim_progress_ = 0.0;
    return;
  }
  if (!animations_enabled_) {
    hover_anim_progress_ = 1.0;
    return;
  }
  hover_anim_progress_ = 0.0;
  hover_anim_->setDuration(kHoverCardAnimMs);
  hover_anim_->start();
}

void AtlasMapWidget::sync_selection_pulse_timer() {
  if (!pulse_timer_) return;
  const bool has_changed_glow = changed_since_enabled_ && !change_highlights_.empty();
  if (animations_enabled_ && (!layout_opts_.selected_pin_id.empty() || has_changed_glow) &&
      plate_valid()) {
    if (!pulse_timer_->isActive()) {
      pulse_clock_.restart();
      pulse_timer_->start();
    }
  } else {
    pulse_timer_->stop();
    selection_pulse_alpha_ = 0.92;
  }
}

bool AtlasMapWidget::pulse_timer_active() const {
  return pulse_timer_ && pulse_timer_->isActive();
}

QPointF AtlasMapWidget::animated_item_pos(const LaidOutItem& item) const {
  if (cluster_fan_progress_ >= 0.999 || cluster_from_pos_.empty()) {
    return QPointF(item.sx, item.sy);
  }
  auto it = cluster_from_pos_.find(item.id);
  if (it == cluster_from_pos_.end()) {
    return QPointF(item.sx, item.sy);
  }
  const Point2D p = interpolate_point(it->second, Point2D{item.sx, item.sy}, cluster_fan_progress_);
  return QPointF(p.x, p.y);
}

bool AtlasMapWidget::is_animating() const {
  return (fly_anim_ && fly_anim_->state() == QAbstractAnimation::Running) ||
         (hover_anim_ && hover_anim_->state() == QAbstractAnimation::Running) ||
         (cluster_anim_ && cluster_anim_->state() == QAbstractAnimation::Running);
}

void AtlasMapWidget::finish_animations_now() {
  if (fly_anim_ && fly_anim_->state() == QAbstractAnimation::Running) {
    fly_anim_->stop();
    view_ = fly_target_view_;
    has_fitted_once_ = true;
    rebuild_layout();
    update_zoom_level_and_lod(/*allow_scene_enter=*/false);
    update_hud_label();
    emit view_changed(view_.zoom, view_.pan_x, view_.pan_y);
  }
  if (hover_anim_ && hover_anim_->state() == QAbstractAnimation::Running) {
    hover_anim_->stop();
    hover_anim_progress_ = 1.0;
  }
  if (cluster_anim_ && cluster_anim_->state() == QAbstractAnimation::Running) {
    cluster_anim_->stop();
    cluster_fan_progress_ = 1.0;
    cluster_from_pos_.clear();
  }
  if (smooth_zoom_.active) {
    const double old_z = std::max(1e-6, view_.zoom);
    const double next_z = clamp_zoom(smooth_zoom_.target_zoom);
    const double ratio = next_z / old_z;
    view_.pan_x = smooth_zoom_.anchor_x - (smooth_zoom_.anchor_x - view_.pan_x) * ratio;
    view_.pan_y = smooth_zoom_.anchor_y - (smooth_zoom_.anchor_y - view_.pan_y) * ratio;
    view_.zoom = next_z;
    smooth_zoom_.sync(view_.zoom);
    has_fitted_once_ = true;
    rebuild_layout();
    update_hud_label();
    update_zoom_level_and_lod(/*allow_scene_enter=*/true);
    emit view_changed(view_.zoom, view_.pan_x, view_.pan_y);
  }
  stop_nav_motion();
  update();
}

void AtlasMapWidget::set_view_state(const MapView& view) {
  cancel_fly_animation();
  stop_nav_motion();
  view_.zoom = clamp_zoom(view.zoom);
  view_.pan_x = view.pan_x;
  view_.pan_y = view.pan_y;
  smooth_zoom_.sync(view_.zoom);
  has_fitted_once_ = true;
  rebuild_layout();
  update_zoom_level_and_lod(/*allow_scene_enter=*/false);
  update_hud_label();
  update();
  emit view_changed(view_.zoom, view_.pan_x, view_.pan_y);
}

void AtlasMapWidget::focus_uv_at(double u, double v, double target_zoom, bool allow_animation) {
  const int pw = !plate_image_.isNull() ? plate_image_.width() : model_.plate.width;
  const int ph = !plate_image_.isNull() ? plate_image_.height() : model_.plate.height;
  if (pw <= 0 || ph <= 0 || width() <= 0 || height() <= 0) {
    set_zoom(target_zoom);
    return;
  }
  const MapView target = focus_uv(static_cast<double>(width()), static_cast<double>(height()),
                                  pw, ph, std::clamp(u, 0.0, 1.0), std::clamp(v, 0.0, 1.0),
                                  clamp_zoom(target_zoom));
  animate_view_to(target, allow_animation);
  if (!allow_animation || !animations_enabled_) {
    update_zoom_level_and_lod(/*allow_scene_enter=*/false);
  }
}

void AtlasMapWidget::set_lod_hook(atlas_scene::LodCallback cb) {
  lod_hook_ = std::move(cb);
  if (lod_hook_) {
    lod_hook_(current_zoom_level_,
              atlas_scene::lod_for_level(current_zoom_level_, view_.zoom, zoom_thresholds_),
              view_.zoom);
  }
}

void AtlasMapWidget::stop_nav_motion() {
  pan_inertia_.stop();
  smooth_zoom_.sync(view_.zoom);
  if (nav_motion_timer_ && nav_motion_timer_->isActive()) {
    nav_motion_timer_->stop();
  }
}

QString AtlasMapWidget::nearest_region_id_for_uv(double u, double v) const {
  if (!layout_opts_.selected_pin_id.empty()) {
    return QString::fromStdString(layout_opts_.selected_pin_id);
  }
  double best_d2 = 1e18;
  std::string best_id;
  for (const auto& pin : model_.pins) {
    const double du = pin.u - u;
    const double dv = pin.v - v;
    const double d2 = du * du + dv * dv;
    if (d2 < best_d2) {
      best_d2 = d2;
      best_id = pin.id;
    }
  }
  return QString::fromStdString(best_id);
}

void AtlasMapWidget::update_zoom_level_and_lod(bool allow_scene_enter) {
  const auto prev = current_zoom_level_;
  const auto next = atlas_scene::classify_zoom_level(view_.zoom, prev, zoom_thresholds_);
  current_zoom_level_ = next;
  if (next != prev) {
    emit zoom_level_changed(static_cast<int>(next), view_.zoom);
    if (lod_hook_) {
      lod_hook_(next, atlas_scene::lod_for_level(next, view_.zoom, zoom_thresholds_), view_.zoom);
    }
    if (allow_scene_enter && continuous_scene_zoom_enabled_ &&
        next == atlas_scene::AtlasZoomLevel::Scene && prev != atlas_scene::AtlasZoomLevel::Scene) {
      double u = 0.5;
      double v = 0.5;
      const int pw = !plate_image_.isNull() ? plate_image_.width() : model_.plate.width;
      const int ph = !plate_image_.isNull() ? plate_image_.height() : model_.plate.height;
      if (pw > 0 && ph > 0 && width() > 0 && height() > 0) {
        const Point2D uv = screen_to_uv(view_, static_cast<double>(width()) * 0.5,
                                        static_cast<double>(height()) * 0.5, pw, ph);
        u = std::clamp(uv.x, 0.0, 1.0);
        v = std::clamp(uv.y, 0.0, 1.0);
      }
      stop_nav_motion();
      emit enter_scene_requested(nearest_region_id_for_uv(u, v), u, v, view_.zoom);
    }
  }
}

void AtlasMapWidget::step_nav_motion() {
  const double dt = std::clamp(static_cast<double>(nav_motion_clock_.restart()) / 1000.0, 0.004, 0.05);
  bool changed = false;
  bool still_going = false;

  if (smooth_zoom_.active) {
    double px = view_.pan_x;
    double py = view_.pan_y;
    const bool z_active = smooth_zoom_.step(dt, px, py, zoom_thresholds_);
    view_.zoom = clamp_zoom(smooth_zoom_.current_zoom);
    view_.pan_x = px;
    view_.pan_y = py;
    changed = true;
    still_going = still_going || z_active;
  }

  if (pan_inertia_.coasting) {
    double dx = 0.0;
    double dy = 0.0;
    const bool p_active = pan_inertia_.step(dt, dx, dy);
    if (std::fabs(dx) > 1e-4 || std::fabs(dy) > 1e-4) {
      view_ = pan_by(view_, dx, dy);
      changed = true;
    }
    still_going = still_going || p_active;
  }

  if (changed) {
    has_fitted_once_ = true;
    rebuild_layout(/*trigger_cluster_anim=*/false);
    update_hud_label();
    update();
    emit view_changed(view_.zoom, view_.pan_x, view_.pan_y);
    update_zoom_level_and_lod(/*allow_scene_enter=*/true);
  }
  if (!still_going && nav_motion_timer_) {
    nav_motion_timer_->stop();
  }
}

void AtlasMapWidget::fit_to_window() {
  const int pw = !plate_image_.isNull() ? plate_image_.width() : model_.plate.width;
  const int ph = !plate_image_.isNull() ? plate_image_.height() : model_.plate.height;
  if (pw <= 0 || ph <= 0 || width() <= 0 || height() <= 0) return;
  const MapView target =
      fit_view(static_cast<double>(width()), static_cast<double>(height()), pw, ph, 18.0);
  animate_view_to(target, /*allow_animation=*/true);
}

void AtlasMapWidget::set_zoom(double target_zoom) {
  cancel_fly_animation();
  const double clamped = clamp_zoom(target_zoom);
  if (std::fabs(clamped - view_.zoom) < 1e-6) return;
  const double cx = static_cast<double>(width()) * 0.5;
  const double cy = static_cast<double>(height()) * 0.5;
  view_ = zoom_at(view_, clamped / view_.zoom, cx, cy);
  has_fitted_once_ = true;
  rebuild_layout();
  update_zoom_level_and_lod(/*allow_scene_enter=*/false);
  update_hud_label();
  update();
  emit view_changed(view_.zoom, view_.pan_x, view_.pan_y);
}

void AtlasMapWidget::zoom_in() {
  const double cx = static_cast<double>(width()) * 0.5;
  const double cy = static_cast<double>(height()) * 0.5;
  const MapView base =
      (fly_anim_ && fly_anim_->state() == QAbstractAnimation::Running) ? fly_target_view_ : view_;
  animate_view_to(zoom_at(base, kButtonZoomStep, cx, cy), /*allow_animation=*/true);
}

void AtlasMapWidget::zoom_out() {
  const double cx = static_cast<double>(width()) * 0.5;
  const double cy = static_cast<double>(height()) * 0.5;
  const MapView base =
      (fly_anim_ && fly_anim_->state() == QAbstractAnimation::Running) ? fly_target_view_ : view_;
  animate_view_to(zoom_at(base, 1.0 / kButtonZoomStep, cx, cy), /*allow_animation=*/true);
}

bool AtlasMapWidget::focus_pin(const QString& pin_id, double target_zoom) {
  const MapPin* pin = model_.find_pin(pin_id.toStdString());
  if (!pin) return false;
  const int pw = !plate_image_.isNull() ? plate_image_.width() : model_.plate.width;
  const int ph = !plate_image_.isNull() ? plate_image_.height() : model_.plate.height;
  if (pw <= 0 || ph <= 0) return false;

  const Point2D uv = current_uv(pin->id);
  set_selected_pin(pin_id);

  const MapView target = focus_uv(static_cast<double>(width()), static_cast<double>(height()),
                                  pw, ph, uv.x, uv.y, target_zoom);
  animate_view_to(target, /*allow_animation=*/true);
  return true;
}

bool AtlasMapWidget::focus_character(const QString& character_id, double target_zoom) {
  const auto pin_ids = model_.pin_ids_for_character(character_id.toStdString());
  if (pin_ids.empty()) {
    set_selected_pin({});
    return false;
  }
  if (!focus_pin(QString::fromStdString(pin_ids.front()), target_zoom)) return false;
  QSet<QString> hl;
  for (const auto& pid : pin_ids) hl.insert(QString::fromStdString(pid));
  set_highlighted_pins(hl);
  return true;
}

void AtlasMapWidget::position_hud() {
  if (!hud_bar_) return;
  // The inspector can leave less room than a single row of zoom controls.
  auto* layout = hud_bar_->layout();
  const int available = std::max(1, width() - 22);
  const int bar_width = std::min(layout->sizeHint().width(), available);
  hud_bar_->resize(bar_width, layout->heightForWidth(bar_width));
  const int x = std::max(10, width() - hud_bar_->width() - 12);
  hud_bar_->move(x, 12);
  if (layers_popover_ && layers_popover_->isVisible()) {
    layers_popover_->adjustSize();
    const int px = std::max(10, width() - layers_popover_->width() - 12);
    layers_popover_->move(px, hud_bar_->geometry().bottom() + 6);
    layers_popover_->raise();
  }
}

QString AtlasMapWidget::format_zoom_hud_text(double zoom, atlas_scene::AtlasZoomLevel level) {
  const double clamped = clamp_zoom(zoom);
  return QStringLiteral("%1 · %2x")
      .arg(QString::fromStdString(atlas_scene::zoom_level_label(level)),
           QString::number(clamped, 'f', 1));
}

QString AtlasMapWidget::zoom_hud_text() const {
  return zoom_label_ ? zoom_label_->text() : QString();
}

void AtlasMapWidget::request_enter_scene() {
  double u = 0.5;
  double v = 0.5;
  QString rid;
  if (!layout_opts_.selected_pin_id.empty()) {
    rid = QString::fromStdString(layout_opts_.selected_pin_id);
    const Point2D uv = current_uv(layout_opts_.selected_pin_id);
    u = std::clamp(uv.x, 0.0, 1.0);
    v = std::clamp(uv.y, 0.0, 1.0);
  } else {
    const int pw = !plate_image_.isNull() ? plate_image_.width() : model_.plate.width;
    const int ph = !plate_image_.isNull() ? plate_image_.height() : model_.plate.height;
    if (pw > 0 && ph > 0 && width() > 0 && height() > 0) {
      const Point2D uv = screen_to_uv(view_, static_cast<double>(width()) * 0.5,
                                      static_cast<double>(height()) * 0.5, pw, ph);
      u = std::clamp(uv.x, 0.0, 1.0);
      v = std::clamp(uv.y, 0.0, 1.0);
    }
    rid = nearest_region_id_for_uv(u, v);
  }
  stop_nav_motion();
  cancel_fly_animation();
  const double target_zoom = std::max(
      view_.zoom,
      atlas_scene::default_zoom_for_level(atlas_scene::AtlasZoomLevel::Scene, zoom_thresholds_));
  emit enter_scene_requested(rid, u, v, target_zoom);
}

void AtlasMapWidget::update_hud_label() {
  if (!zoom_label_) return;
  const auto lvl =
      atlas_scene::classify_zoom_level(view_.zoom, current_zoom_level_, zoom_thresholds_);
  zoom_label_->setText(format_zoom_hud_text(view_.zoom, lvl));
  if (zoom_out_btn_) zoom_out_btn_->setEnabled(view_.zoom > kMinZoom + 1e-3);
  if (zoom_in_btn_) zoom_in_btn_->setEnabled(view_.zoom < kMaxZoom - 1e-3);
  position_hud();
}

void AtlasMapWidget::set_hovered_item(std::string item_id) {
  const bool clearing_bldg = !item_id.empty() && !hovered_building_id_.empty();
  if (layout_opts_.hovered_item_id == item_id && !clearing_bldg) return;
  const bool becoming_visible = !item_id.empty() && layout_opts_.hovered_item_id.empty();
  layout_opts_.hovered_item_id = std::move(item_id);
  if (clearing_bldg) {
    hovered_building_region_id_.clear();
    hovered_building_id_.clear();
    emit building_hovered(QString(), QString());
  }
  rebuild_layout();
  if (becoming_visible || (layout_opts_.hovered_item_id.empty() && hovered_building_id_.empty())) {
    start_hover_animation(!layout_opts_.hovered_item_id.empty());
  }
  update();
  emit pin_hovered(QString::fromStdString(layout_opts_.hovered_item_id));
}

void AtlasMapWidget::set_hovered_building_internal(std::string region_id, std::string building_id) {
  if (building_id.empty()) region_id.clear();
  const bool clearing_pin = !building_id.empty() && !layout_opts_.hovered_item_id.empty();
  if (hovered_building_region_id_ == region_id && hovered_building_id_ == building_id &&
      !clearing_pin) {
    return;
  }
  const bool becoming_visible = !building_id.empty() && hovered_building_id_.empty();
  hovered_building_region_id_ = std::move(region_id);
  hovered_building_id_ = std::move(building_id);
  if (clearing_pin) {
    layout_opts_.hovered_item_id.clear();
    emit pin_hovered(QString());
  }
  rebuild_layout();
  if (becoming_visible || (layout_opts_.hovered_item_id.empty() && hovered_building_id_.empty())) {
    start_hover_animation(!hovered_building_id_.empty());
  }
  update();
  emit building_hovered(QString::fromStdString(hovered_building_region_id_),
                        QString::fromStdString(hovered_building_id_));
}

}  // namespace rp::dashboard::atlas
