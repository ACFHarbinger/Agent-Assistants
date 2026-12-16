#include "atlas_map_widget.hpp"

#include "atlas_map_widget_detail.hpp"

#include <QFrame>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QTimer>
#include <QToolButton>
#include <QVariantAnimation>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace rp::dashboard::atlas {

// ---------------------------------------------------------------------------
// Input handling (cancels fly-to immediately on user input; preserves Nudge!)
// ---------------------------------------------------------------------------

void AtlasMapWidget::resizeEvent(QResizeEvent* event) {
  QWidget::resizeEvent(event);
  position_hud();
  if (!has_fitted_once_ && !plate_image_.isNull()) {
    view_ = fit_view(static_cast<double>(width()), static_cast<double>(height()),
                     plate_image_.width(), plate_image_.height(), 18.0);
    has_fitted_once_ = true;
    rebuild_layout();
    update_hud_label();
  } else {
    rebuild_layout();
  }
}

void AtlasMapWidget::mousePressEvent(QMouseEvent* event) {
  if (event->button() != Qt::LeftButton && event->button() != Qt::MiddleButton) {
    QWidget::mousePressEvent(event);
    return;
  }
  cancel_fly_animation();
  setFocus(Qt::MouseFocusReason);
  press_pos_ = event->position();
  last_drag_pos_ = event->position();
  pointer_moved_during_press_ = false;

  if (nudge_mode_ && event->button() == Qt::LeftButton && plate_valid()) {
    if (auto hit = hit_test_layout(laid_out_, press_pos_.x(), press_pos_.y())) {
      if (!laid_out_[*hit].is_cluster) {
        dragging_nudge_ = true;
        nudging_is_building_ = false;
        nudge_focus_building_ = false;
        nudging_pin_id_ = laid_out_[*hit].id;
        nudge_start_uv_ = current_uv(nudging_pin_id_);
        setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
      }
    } else if (buildings_enabled_ && !laid_out_buildings_.empty()) {
      if (auto bhit = hit_test_buildings(laid_out_buildings_, press_pos_.x(), press_pos_.y())) {
        const LaidOutBuilding& b = laid_out_buildings_[*bhit];
        dragging_nudge_ = true;
        nudging_is_building_ = true;
        nudge_focus_building_ = true;
        nudging_building_region_id_ = b.region_id;
        nudging_building_id_ = b.building_id;
        nudge_start_uv_ = current_building_uv(b.region_id, b.building_id);
        setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
      }
    }
  }

  dragging_pan_ = true;
  stop_nav_motion();
  pan_inertia_.begin_drag();
  pan_drag_clock_.restart();
  setCursor(Qt::ClosedHandCursor);
  event->accept();
}

void AtlasMapWidget::mouseMoveEvent(QMouseEvent* event) {
  const QPointF pos = event->position();

  if (dragging_nudge_ && plate_valid()) {
    if (!pointer_moved_during_press_ && (pos - press_pos_).manhattanLength() < kDragThresholdPx) {
      event->accept();
      return;
    }
    const Point2D uv = screen_to_uv(view_, pos.x(), pos.y(), plate_image_.width(),
                                    plate_image_.height());
    const double u = std::clamp(uv.x, 0.0, 1.0);
    const double v = std::clamp(uv.y, 0.0, 1.0);
    if (nudging_is_building_ && !nudging_building_id_.empty()) {
      building_uv_overrides_[building_override_key(nudging_building_region_id_,
                                                   nudging_building_id_)] = Point2D{u, v};
      selected_building_region_id_ = nudging_building_region_id_;
      selected_building_id_ = nudging_building_id_;
      nudge_focus_building_ = true;
      pointer_moved_during_press_ = true;
      rebuild_layout();
      update();
      emit building_nudged(QString::fromStdString(nudging_building_region_id_),
                           QString::fromStdString(nudging_building_id_), u, v);
      event->accept();
      return;
    }
    if (!nudging_is_building_ && !nudging_pin_id_.empty()) {
      layout_opts_.uv_overrides[nudging_pin_id_] = Point2D{u, v};
      pointer_moved_during_press_ = true;
      rebuild_layout();
      update();
      emit pin_nudged(QString::fromStdString(nudging_pin_id_), u, v);
      event->accept();
      return;
    }
  }

  if (dragging_pan_) {
    const QPointF delta = pos - last_drag_pos_;
    last_drag_pos_ = pos;
    if ((pos - press_pos_).manhattanLength() >= kDragThresholdPx) {
      pointer_moved_during_press_ = true;
    }
    if (pointer_moved_during_press_) {
      cancel_fly_animation();
      const double dt = std::max(0.004, static_cast<double>(pan_drag_clock_.restart()) / 1000.0);
      pan_inertia_.sample_drag(delta.x(), delta.y(), dt);
      view_ = pan_by(view_, delta.x(), delta.y());
      has_fitted_once_ = true;
      rebuild_layout();
      update();
      emit view_changed(view_.zoom, view_.pan_x, view_.pan_y);
    }
    event->accept();
    return;
  }

  if (!plate_valid()) {
    set_hovered_item("");
    set_hovered_building_internal("", "");
    return;
  }

  // Hit-testing mirrors Z-order: pins/clusters sit ABOVE buildings, so pins win first.
  if (auto hit = hit_test_layout(laid_out_, pos.x(), pos.y())) {
    setCursor(nudge_mode_ ? Qt::OpenHandCursor : Qt::PointingHandCursor);
    set_hovered_item(laid_out_[*hit].id);
  } else if (buildings_enabled_ && !laid_out_buildings_.empty()) {
    if (auto bhit = hit_test_buildings(laid_out_buildings_, pos.x(), pos.y())) {
      setCursor(nudge_mode_ ? Qt::OpenHandCursor : Qt::PointingHandCursor);
      const LaidOutBuilding& b = laid_out_buildings_[*bhit];
      set_hovered_building_internal(b.region_id, b.building_id);
    } else {
      setCursor(nudge_mode_ ? Qt::CrossCursor : Qt::ArrowCursor);
      set_hovered_item("");
      set_hovered_building_internal("", "");
    }
  } else {
    setCursor(nudge_mode_ ? Qt::CrossCursor : Qt::ArrowCursor);
    set_hovered_item("");
    set_hovered_building_internal("", "");
  }
  event->accept();
}

void AtlasMapWidget::mouseReleaseEvent(QMouseEvent* event) {
  if (dragging_nudge_) {
    dragging_nudge_ = false;
    if (nudging_is_building_) {
      const std::string rid = nudging_building_region_id_;
      const std::string bid = nudging_building_id_;
      nudging_is_building_ = false;
      nudging_building_region_id_.clear();
      nudging_building_id_.clear();
      if (pointer_moved_during_press_) {
        const Point2D end = current_building_uv(rid, bid);
        emit building_nudge_finished(QString::fromStdString(rid), QString::fromStdString(bid),
                                     nudge_start_uv_.x, nudge_start_uv_.y, end.x, end.y);
      } else {
        selected_building_region_id_ = rid;
        selected_building_id_ = bid;
        nudge_focus_building_ = true;
        rebuild_layout();
        update();
      }
    } else {
      if (pointer_moved_during_press_) {
        const Point2D end = current_uv(nudging_pin_id_);
        emit nudge_finished(QString::fromStdString(nudging_pin_id_), nudge_start_uv_.x,
                            nudge_start_uv_.y, end.x, end.y);
      } else {
        layout_opts_.selected_pin_id = nudging_pin_id_;
        nudge_focus_building_ = false;
        sync_selection_pulse_timer();
        rebuild_layout();
        update();
        emit pin_clicked(QString::fromStdString(nudging_pin_id_));
      }
      nudging_pin_id_.clear();
    }
    setCursor(nudge_mode_ ? Qt::CrossCursor : Qt::ArrowCursor);
    event->accept();
    return;
  }

  const bool was_pan = dragging_pan_;
  dragging_pan_ = false;
  setCursor(nudge_mode_ ? Qt::CrossCursor : Qt::ArrowCursor);
  if (was_pan && pointer_moved_during_press_ && animations_enabled_) {
    pan_inertia_.release_drag();
    if (pan_inertia_.coasting && nav_motion_timer_) {
      nav_motion_clock_.restart();
      if (!nav_motion_timer_->isActive()) nav_motion_timer_->start();
    }
  } else {
    pan_inertia_.stop();
  }

  if (was_pan && !pointer_moved_during_press_ && event->button() == Qt::LeftButton &&
      plate_valid()) {
    const QPointF pos = event->position();
    if (auto hit = hit_test_layout(laid_out_, pos.x(), pos.y())) {
      const LaidOutItem item = laid_out_[*hit];
      selected_building_region_id_.clear();
      selected_building_id_.clear();
      if (item.is_cluster) {
        QStringList members;
        for (const auto& mid : item.member_ids) {
          members << QString::fromStdString(mid);
        }
        emit cluster_clicked(QString::fromStdString(item.id), members);
      } else {
        set_selected_pin(QString::fromStdString(item.id));
        emit pin_clicked(QString::fromStdString(item.id));
      }
    } else if (!nudge_mode_ && buildings_enabled_ && !laid_out_buildings_.empty()) {
      if (auto bhit = hit_test_buildings(laid_out_buildings_, pos.x(), pos.y())) {
        const LaidOutBuilding b = laid_out_buildings_[*bhit];
        selected_building_region_id_ = b.region_id;
        selected_building_id_ = b.building_id;
        set_selected_pin(QString::fromStdString(b.region_id));
        rebuild_layout();
        update();
        emit building_clicked(QString::fromStdString(b.region_id),
                              QString::fromStdString(b.building_id));
      }
    }
  }
  event->accept();
}

void AtlasMapWidget::mouseDoubleClickEvent(QMouseEvent* event) {
  if (event->button() != Qt::LeftButton || !plate_valid()) {
    QWidget::mouseDoubleClickEvent(event);
    return;
  }
  const QPointF pos = event->position();
  if (auto hit = hit_test_layout(laid_out_, pos.x(), pos.y())) {
    const LaidOutItem item = laid_out_[*hit];
    if (item.is_cluster) {
      const double target_z = std::max(2.4, view_.zoom * 1.8);
      const MapView target = focus_uv(static_cast<double>(width()), static_cast<double>(height()),
                                      plate_image_.width(), plate_image_.height(), item.u, item.v,
                                      target_z);
      animate_view_to(target, /*allow_animation=*/true);
      event->accept();
      return;
    }
  }
  animate_view_to(zoom_at(view_, 1.5, pos.x(), pos.y()), /*allow_animation=*/true);
  event->accept();
}

bool AtlasMapWidget::event(QEvent* ev) {
  if (ev->type() == QEvent::NativeGesture) {
    auto* ng = static_cast<QNativeGestureEvent*>(ev);
    if (ng->gestureType() == Qt::ZoomNativeGesture) {
      cancel_fly_animation();
      const QPointF pos = ng->position();
      const double factor = std::max(0.5, 1.0 + ng->value());
      if (animations_enabled_) {
        if (!smooth_zoom_.active) smooth_zoom_.sync(view_.zoom);
        smooth_zoom_.add_pinch_factor(factor, pos.x(), pos.y(), zoom_thresholds_);
        nav_motion_clock_.restart();
        if (nav_motion_timer_ && !nav_motion_timer_->isActive()) nav_motion_timer_->start();
      } else {
        view_ = zoom_at(view_, factor, pos.x(), pos.y());
        smooth_zoom_.sync(view_.zoom);
        has_fitted_once_ = true;
        rebuild_layout(/*trigger_cluster_anim=*/true);
        update_hud_label();
        update();
        emit view_changed(view_.zoom, view_.pan_x, view_.pan_y);
        update_zoom_level_and_lod(/*allow_scene_enter=*/true);
      }
      ng->accept();
      return true;
    }
  }
  return QWidget::event(ev);
}

void AtlasMapWidget::wheelEvent(QWheelEvent* event) {
  const double dy = static_cast<double>(event->angleDelta().y());
  if (std::fabs(dy) < 1e-6) {
    event->ignore();
    return;
  }
  cancel_fly_animation();
  const QPointF pos = event->position();
  if (animations_enabled_) {
    if (!smooth_zoom_.active) smooth_zoom_.sync(view_.zoom);
    smooth_zoom_.add_wheel_delta(dy, pos.x(), pos.y(), zoom_thresholds_);
    nav_motion_clock_.restart();
    if (nav_motion_timer_ && !nav_motion_timer_->isActive()) nav_motion_timer_->start();
  } else {
    const double steps = dy / 120.0;
    const double factor = std::pow(kWheelZoomStep, steps);
    view_ = zoom_at(view_, factor, pos.x(), pos.y());
    smooth_zoom_.sync(view_.zoom);
    has_fitted_once_ = true;
    rebuild_layout(/*trigger_cluster_anim=*/true);
    update_hud_label();
    update();
    emit view_changed(view_.zoom, view_.pan_x, view_.pan_y);
    update_zoom_level_and_lod(/*allow_scene_enter=*/true);
  }
  event->accept();
}

void AtlasMapWidget::leaveEvent(QEvent* event) {
  set_hovered_item("");
  set_hovered_building_internal("", "");
  QWidget::leaveEvent(event);
}

void AtlasMapWidget::keyPressEvent(QKeyEvent* event) {
  constexpr double kKeyPanPx = 64.0;
  // Esc during a nudge drag puts the pin or building back where the drag started.
  if (event->key() == Qt::Key_Escape && dragging_nudge_) {
    if (nudging_is_building_ && !nudging_building_id_.empty()) {
      const QString rid = QString::fromStdString(nudging_building_region_id_);
      const QString bid = QString::fromStdString(nudging_building_id_);
      building_uv_overrides_[building_override_key(nudging_building_region_id_,
                                                   nudging_building_id_)] = nudge_start_uv_;
      dragging_nudge_ = false;
      nudging_is_building_ = false;
      nudging_building_region_id_.clear();
      nudging_building_id_.clear();
      setCursor(Qt::CrossCursor);
      rebuild_layout();
      update();
      emit building_nudged(rid, bid, nudge_start_uv_.x, nudge_start_uv_.y);
      event->accept();
      return;
    }
    if (!nudging_is_building_ && !nudging_pin_id_.empty()) {
      const QString id = QString::fromStdString(nudging_pin_id_);
      layout_opts_.uv_overrides[nudging_pin_id_] = nudge_start_uv_;
      dragging_nudge_ = false;
      nudging_pin_id_.clear();
      setCursor(Qt::CrossCursor);
      rebuild_layout();
      update();
      emit pin_nudged(id, nudge_start_uv_.x, nudge_start_uv_.y);
      event->accept();
      return;
    }
  }
  if (event->key() == Qt::Key_Escape) {
    if (layers_popover_visible()) {
      set_layers_popover_visible(false);
      event->accept();
      return;
    }
    if (!selected_building_id_.empty() || !layout_opts_.selected_pin_id.empty()) {
      set_selected_building(QString(), QString());
      set_selected_pin(QString());
      event->accept();
      return;
    }
  }
  // Nudge mode: arrow keys move the selected building (when visible) or pin by one plate px (Shift: ten).
  if (nudge_mode_) {
    const bool bldg_active = nudge_focus_building_ && buildings_enabled_ &&
                             !laid_out_buildings_.empty() && !selected_building_id_.empty();
    if (bldg_active || !layout_opts_.selected_pin_id.empty()) {
      const double step = (event->modifiers() & Qt::ShiftModifier) ? 10.0 : 1.0;
      auto move_target = [&](double dx, double dy) {
        if (bldg_active) {
          nudge_selected_building_by_plate_px(dx, dy);
        } else {
          nudge_selected_by_plate_px(dx, dy);
        }
      };
      switch (event->key()) {
        case Qt::Key_Left: move_target(-step, 0.0); event->accept(); return;
        case Qt::Key_Right: move_target(step, 0.0); event->accept(); return;
        case Qt::Key_Up: move_target(0.0, -step); event->accept(); return;
        case Qt::Key_Down: move_target(0.0, step); event->accept(); return;
        default: break;
      }
    }
  }
  const double pan_step = (event->modifiers() & Qt::ShiftModifier) ? (kKeyPanPx * 2.0) : kKeyPanPx;
  auto pan_map = [&](double dx, double dy) {
    stop_nav_motion();
    if (animations_enabled_ && !event->isAutoRepeat() && isVisible()) {
      const MapView base =
          (fly_anim_ && fly_anim_->state() == QAbstractAnimation::Running) ? fly_target_view_ : view_;
      animate_view_to(pan_by(base, dx, dy), /*allow_animation=*/true);
      return;
    }
    cancel_fly_animation();
    view_ = pan_by(view_, dx, dy);
    rebuild_layout();
    update();
    emit view_changed(view_.zoom, view_.pan_x, view_.pan_y);
  };
  switch (event->key()) {
    case Qt::Key_Plus:
    case Qt::Key_Equal:
      zoom_in();
      event->accept();
      return;
    case Qt::Key_Minus:
    case Qt::Key_Underscore:
      zoom_out();
      event->accept();
      return;
    case Qt::Key_0:
    case Qt::Key_Home:
      fit_to_window();
      event->accept();
      return;
    case Qt::Key_Left:
    case Qt::Key_A:
      pan_map(pan_step, 0.0);
      event->accept();
      return;
    case Qt::Key_Right:
    case Qt::Key_D:
      pan_map(-pan_step, 0.0);
      event->accept();
      return;
    case Qt::Key_Up:
    case Qt::Key_W:
      pan_map(0.0, pan_step);
      event->accept();
      return;
    case Qt::Key_Down:
    case Qt::Key_S:
      pan_map(0.0, -pan_step);
      event->accept();
      return;
    default:
      break;
  }
  QWidget::keyPressEvent(event);
}

}  // namespace rp::dashboard::atlas
