// AtlasSceneViewport gesture, mouse, wheel and keyboard handling.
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

bool AtlasSceneViewport::event(QEvent* ev) {
  if (ev->type() == QEvent::KeyPress) {
    auto* ke = static_cast<QKeyEvent*>(ev);
    if (ke->key() == Qt::Key_Tab) {
      toggle_camera_mode();
      ke->accept();
      return true;
    }
  }
  if (ev->type() == QEvent::NativeGesture) {
    auto* ng = static_cast<QNativeGestureEvent*>(ev);
    if (ng->gestureType() == Qt::ZoomNativeGesture) {
      const double factor = std::max(0.5, 1.0 - ng->value());
      if (camera_.mode == CameraMode::Orbit && factor > 1.0 && camera_.distance >= 110.0) {
        emit exit_to_map_requested(thresholds_.scene_exit - 0.4);
      } else {
        camera_.dolly(factor);
        update_hud_labels();
        update();
      }
      ng->accept();
      return true;
    }
  }
  return QWidget::event(ev);
}

void AtlasSceneViewport::mousePressEvent(QMouseEvent* event) {
  setFocus(Qt::MouseFocusReason);
  last_mouse_pos_ = event->position();
  press_mouse_pos_ = event->position();
  left_drag_moved_ = false;
  if (event->button() == Qt::LeftButton) {
    dragging_orbit_ = true;
    setCursor(Qt::ClosedHandCursor);
    event->accept();
    return;
  }
  if (event->button() == Qt::RightButton || event->button() == Qt::MiddleButton) {
    dragging_pan_ = true;
    setCursor(Qt::SizeAllCursor);
    event->accept();
    return;
  }
  QWidget::mousePressEvent(event);
}

void AtlasSceneViewport::mouseMoveEvent(QMouseEvent* event) {
  const QPointF pos = event->position();
  const QPointF delta = pos - last_mouse_pos_;
  last_mouse_pos_ = pos;
  if (dragging_orbit_) {
    if ((pos - press_mouse_pos_).manhattanLength() > 4.0) {
      left_drag_moved_ = true;
    }
    const double pitch_sign = (camera_.mode == CameraMode::Orbit) ? 0.25 : -0.22;
    camera_.orbit_or_look(delta.x() * 0.30, delta.y() * pitch_sign);
    update_hud_labels();
    update();
    event->accept();
    return;
  }
  if (dragging_pan_) {
    const double scale = std::max(0.02, camera_.distance * 0.0025);
    camera_.pan_ground(-delta.x() * scale, delta.y() * scale);
    update_hud_labels();
    update();
    event->accept();
    return;
  }
  const int hit = hit_test_building(pos);
  const QString next_hover =
      (hit >= 0) ? QString::fromStdString(sites_[static_cast<std::size_t>(hit)].id) : QString();
  setCursor(hit >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
  if (next_hover != hovered_site_id_) {
    hovered_site_id_ = next_hover;
    update();
  }
  QWidget::mouseMoveEvent(event);
}

void AtlasSceneViewport::mouseReleaseEvent(QMouseEvent* event) {
  if (dragging_orbit_ || dragging_pan_) {
    const bool was_left_click =
        (event->button() == Qt::LeftButton) && dragging_orbit_ && !left_drag_moved_;
    dragging_orbit_ = false;
    dragging_pan_ = false;
    left_drag_moved_ = false;
    const int hit = hit_test_building(event->position());
    setCursor(hit >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
    if (was_left_click) {
      if (hit >= 0) {
        selected_site_id_ = QString::fromStdString(sites_[static_cast<std::size_t>(hit)].id);
        hovered_site_id_ = selected_site_id_;
        update_focus_controls();
        emit building_selected(selected_site_id_);
        update();
      } else if (!selected_site_id_.isEmpty()) {
        selected_site_id_.clear();
        update_focus_controls();
        emit building_selected(QString());
        update();
      }
    }
    event->accept();
    return;
  }
  QWidget::mouseReleaseEvent(event);
}

void AtlasSceneViewport::mouseDoubleClickEvent(QMouseEvent* event) {
  if (event->button() == Qt::LeftButton) {
    const int hit = hit_test_building(event->position());
    if (hit >= 0) {
      focus_site(sites_[static_cast<std::size_t>(hit)].id);
      event->accept();
      return;
    }
  }
  QWidget::mouseDoubleClickEvent(event);
}

void AtlasSceneViewport::leaveEvent(QEvent* event) {
  if (!hovered_site_id_.isEmpty()) {
    hovered_site_id_.clear();
    if (!dragging_orbit_ && !dragging_pan_) setCursor(Qt::ArrowCursor);
    update();
  }
  QWidget::leaveEvent(event);
}

void AtlasSceneViewport::wheelEvent(QWheelEvent* event) {
  const double dy = static_cast<double>(event->angleDelta().y());
  if (std::fabs(dy) < 1e-6) {
    event->ignore();
    return;
  }
  const double steps = dy / 120.0;
  // Zooming out past max orbit distance smoothly returns to the Atlas map at Street level.
  if (steps < 0.0 && camera_.mode == CameraMode::Orbit && camera_.distance >= 110.0) {
    emit exit_to_map_requested(thresholds_.scene_exit - 0.4);
    event->accept();
    return;
  }
  const double factor = std::pow(1.15, -steps);
  camera_.dolly(factor);
  update_hud_labels();
  update();
  event->accept();
}

void AtlasSceneViewport::keyPressEvent(QKeyEvent* event) {
  const bool fast = (event->modifiers() & Qt::ShiftModifier) != 0;
  const double step = fast ? 3.5 : 1.2;
  switch (event->key()) {
    case Qt::Key_W:
    case Qt::Key_Up:
      camera_.move_walk(step, 0.0, 0.0);
      break;
    case Qt::Key_S:
    case Qt::Key_Down:
      camera_.move_walk(-step, 0.0, 0.0);
      break;
    case Qt::Key_A:
    case Qt::Key_Left:
      camera_.move_walk(0.0, -step, 0.0);
      break;
    case Qt::Key_D:
    case Qt::Key_Right:
      camera_.move_walk(0.0, step, 0.0);
      break;
    case Qt::Key_Q:
      camera_.orbit_or_look(-8.0, 0.0);
      break;
    case Qt::Key_E:
      camera_.orbit_or_look(8.0, 0.0);
      break;
    case Qt::Key_Plus:
    case Qt::Key_Equal:
      camera_.dolly(0.85);
      break;
    case Qt::Key_Minus:
      if (camera_.mode == CameraMode::Orbit && camera_.distance >= 110.0) {
        emit exit_to_map_requested(thresholds_.scene_exit - 0.4);
        event->accept();
        return;
      }
      camera_.dolly(1.18);
      break;
    case Qt::Key_BracketLeft:
      cycle_focused_site(-1);
      event->accept();
      return;
    case Qt::Key_BracketRight:
      cycle_focused_site(1);
      event->accept();
      return;
    case Qt::Key_I:
      set_hud_visible(!hud_visible_);
      event->accept();
      return;
    case Qt::Key_Tab:
      toggle_camera_mode();
      event->accept();
      return;
    case Qt::Key_F:
    case Qt::Key_R:
      reset_camera();
      event->accept();
      return;
    case Qt::Key_Escape:
    case Qt::Key_Backspace:
      emit exit_to_map_requested(default_zoom_for_level(AtlasZoomLevel::Street, thresholds_));
      event->accept();
      return;
    default:
      QWidget::keyPressEvent(event);
      return;
  }
  update_hud_labels();
  update();
  event->accept();
}

}  // namespace rp::dashboard::atlas_scene
