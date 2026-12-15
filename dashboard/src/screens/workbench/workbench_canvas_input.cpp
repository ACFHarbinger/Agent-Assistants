#include "screens/workbench/workbench_canvas.hpp"

#include <QBrush>
#include <QColor>
#include <QFont>
#include <QGraphicsEllipseItem>
#include <QGraphicsItem>
#include <QGraphicsRectItem>
#include <QGraphicsScene>
#include <QGraphicsSceneMouseEvent>
#include <QGraphicsSimpleTextItem>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

#include "workbench_canvas_detail.hpp"

namespace rp::dashboard::workbench {

void WorkbenchCanvas::begin_wire_drag(const std::string& from_node_id,
                                      const std::string& from_port_name,
                                      const QPointF& scene_pos) {
  wiring_ = true;
  wire_from_node_ = from_node_id;
  wire_from_port_ = from_port_name;
  wire_start_pos_ = scene_pos;
  if (preview_path_) {
    scene_->removeItem(preview_path_);
    delete preview_path_;
  }
  preview_path_ = new QGraphicsPathItem();
  preview_path_->setPen(QPen(QColor("#d4af37"), 2.0, Qt::DashLine));
  preview_path_->setZValue(5);
  scene_->addItem(preview_path_);
}

void WorkbenchCanvas::update_wire_drag(const QPointF& scene_pos) {
  if (!wiring_ || !preview_path_ || !graph_) return;
  preview_path_->setPath(make_bezier_path(wire_start_pos_, scene_pos, graph_->mode));
}

void WorkbenchCanvas::finish_wire_drag(const QPointF& scene_pos) {
  if (!wiring_) return;
  wiring_ = false;
  if (preview_path_) {
    scene_->removeItem(preview_path_);
    delete preview_path_;
    preview_path_ = nullptr;
  }
  for (auto* node_item : node_items_) {
    if (node_item->node_id() == wire_from_node_) continue;
    if (auto* pin = node_item->hit_input_pin(scene_pos)) {
      emit edge_requested(QString::fromStdString(wire_from_node_),
                          QString::fromStdString(wire_from_port_),
                          QString::fromStdString(pin->node_id()),
                          QString::fromStdString(pin->port_name()));
      return;
    }
  }
}

void WorkbenchCanvas::on_scene_selection_changed() {
  if (rebuilding_) return;
  const auto nids = selected_node_ids();
  emit selection_changed_count(static_cast<int>(nids.size()));
  if (!nids.empty()) {
    emit node_selected(QString::fromStdString(nids.front()));
    return;
  }
  const std::string eid = selected_edge_id();
  if (!eid.empty()) {
    emit edge_selected(QString::fromStdString(eid));
    return;
  }
  emit node_selected(QString());
}

void WorkbenchCanvas::wheelEvent(QWheelEvent* event) {
  const double factor = event->angleDelta().y() > 0 ? 1.15 : (1.0 / 1.15);
  scale(factor, factor);
  event->accept();
}

void WorkbenchCanvas::keyPressEvent(QKeyEvent* event) {
  if (event->matches(QKeySequence::Undo)) {
    emit undo_requested();
    event->accept();
    return;
  }
  if (event->matches(QKeySequence::Redo)) {
    emit redo_requested();
    event->accept();
    return;
  }
  if (event->matches(QKeySequence::Copy)) {
    emit copy_requested();
    event->accept();
    return;
  }
  if (event->matches(QKeySequence::Paste)) {
    emit paste_requested();
    event->accept();
    return;
  }
  if ((event->modifiers() & Qt::ControlModifier) && event->key() == Qt::Key_G) {
    if (event->modifiers() & Qt::ShiftModifier) {
      emit ungroup_requested();
    } else {
      emit group_requested();
    }
    event->accept();
    return;
  }
  if (event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace) {
    emit delete_requested();
    event->accept();
    return;
  }
  QGraphicsView::keyPressEvent(event);
}

void WorkbenchCanvas::mouseMoveEvent(QMouseEvent* event) {
  if (wiring_) {
    update_wire_drag(mapToScene(event->pos()));
    event->accept();
    return;
  }
  QGraphicsView::mouseMoveEvent(event);
}

void WorkbenchCanvas::mouseReleaseEvent(QMouseEvent* event) {
  if (wiring_) {
    finish_wire_drag(mapToScene(event->pos()));
    event->accept();
    return;
  }
  QGraphicsView::mouseReleaseEvent(event);
}

}  // namespace rp::dashboard::workbench
