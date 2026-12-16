// Orion Topology: camera, rebuild, selection and the canvas delegate.

#include "ca_topology_screen.hpp"

#include <QContextMenuEvent>
#include <QDateTime>
#include <QFrame>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QSignalBlocker>
#include <QSplitter>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

#include "net/api_client.hpp"
#include "ca_topology_screen_detail.hpp"

namespace rp::dashboard::ca_topology {

using detail_ca_topology_screen::kItemPickKind;
using detail_ca_topology_screen::kItemPickId;
using detail_ca_topology_screen::q;

namespace {

constexpr int kDragThresholdPx = 4;

Pick pick_of(const Mark& mark) {
  const bool node = mark.kind == "hub" || mark.kind == "agent";
  return Pick{node ? DrawKind::kNode : DrawKind::kLink, mark.id};
}

}  // namespace

void CaTopologyWidget::zoom_by(double wheel_steps) {
  if (auto_fit_) {
    camera_ = camera_for(canvas_->size());
    auto_fit_ = false;
  }
  set_camera(zoom_camera(camera_, wheel_steps));
}

Camera CaTopologyWidget::camera_for(const QSize& size) const {
  return auto_fit_ ? fit_camera(camera_, size.width(), size.height()) : camera_;
}

void CaTopologyWidget::rebuild() {
  view_ = build_view(data_, window_, now_ms_, filter_);
  subtitle_label_->setText(q(view_.subtitle));

  if (filter_) {
    std::string name = *filter_;
    for (const Agent& a : data_.agents)
      if (a.id == *filter_ && !a.display_name.empty()) name = a.display_name;
    filter_chip_->setText(QStringLiteral("Agent: %1  ✕").arg(q(name)));
    filter_chip_->setVisible(true);
  } else {
    filter_chip_->setVisible(false);
  }

  // A selection that left the graph is dropped.
  if (selected_ && !mark_for(view_.graph, *selected_)) selected_.reset();
  if (hover_ && !mark_for(view_.graph, *hover_)) hover_.reset();

  marks_list_->clear();
  // One row per node and edge, named by what it belongs to (React lists bare marks).
  auto add_row = [this](const std::string& name, const Mark& mark) {
    auto* item = new QTreeWidgetItem(marks_list_);
    item->setText(0, q(name + " \xC2\xB7 " + mark.label));
    item->setText(1, q(format_mark_value(mark)));
    item->setText(2, q(mark.bucket));
    item->setText(3, q(provenance_name(mark.provenance)));
    const Pick pick = pick_of(mark);
    item->setData(0, kItemPickKind, static_cast<int>(pick.kind));
    item->setData(0, kItemPickId, q(pick.id));
    item->setToolTip(0, q(mark_readout(mark)));
  };
  for (const GraphNode& n : view_.graph.nodes) add_row(n.label, n.mark);
  for (const GraphEdge& e : view_.graph.edges) add_row(e.label, e.mark);
  for (int col = 0; col < 3; ++col) marks_list_->resizeColumnToContents(col);
  show_detail();
  canvas_->update();
}

void CaTopologyWidget::show_detail() {
  if (!selected_) {
    detail_label_->setText(loaded_ || !view_.graph.nodes.empty()
                               ? QStringLiteral("Nothing selected.")
                               : QStringLiteral("Not read yet. Open the screen or press Refresh."));
    return;
  }
  QStringList lines;
  if (selected_->kind == DrawKind::kNode) {
    for (const GraphNode& n : view_.graph.nodes) {
      if (n.id != selected_->id) continue;
      lines << q(n.label + " \xC2\xB7 " + n.role);
      lines << q(n.metric_label + ": " + n.metric);
      QStringList data;
      for (const auto& [key, value] : n.data) data << q(key + ": " + value);
      if (!data.isEmpty()) lines << data.join(QStringLiteral(" · "));
      lines << q(mark_readout(n.mark));
    }
  } else {
    for (const GraphEdge& e : view_.graph.edges) {
      if (e.id != selected_->id) continue;
      lines << q(e.label) + (e.active ? QStringLiteral(" · pending") : QString());
      lines << q(mark_readout(e.mark));
      if (!e.mark.target_id.empty()) lines << q("Latest " + e.mark.target_kind + ": " + e.mark.target_id);
    }
  }
  detail_label_->setText(lines.join(QStringLiteral("\n")));
}

void CaTopologyWidget::activate(const Pick& pick, Qt::MouseButton button) {
  const Mark* mark = mark_for(view_.graph, pick);
  if (!mark) return;
  if (button == Qt::RightButton) {
    if (!mark->agent_id.empty()) set_agent_filter(mark->agent_id);
    return;
  }
  selected_ = pick;
  for (int row = 0; row < marks_list_->topLevelItemCount(); ++row) {
    QTreeWidgetItem* item = marks_list_->topLevelItem(row);
    if (item->data(0, kItemPickId).toString() == q(pick.id) &&
        item->data(0, kItemPickKind).toInt() == static_cast<int>(pick.kind)) {
      const QSignalBlocker block(marks_list_);
      marks_list_->setCurrentItem(item);
    }
  }
  show_detail();
  canvas_->update();
}

const ThemePalette& CaTopologyWidget::palette() const {
  for (const QWidget* w = this; w; w = w->parentWidget()) {
    const QVariant theme = w->property("theme_id");
    if (theme.isValid()) return rp::dashboard::palette_for(theme.toString().toStdString());
  }
  return rp::dashboard::palette_for("velvet");
}

PaintState CaTopologyWidget::paint_state() const {
  PaintState state;
  state.palette = &palette();
  state.hover = hover_;
  state.selected = selected_;
  if (view_.empty_roster) {
    state.empty_text = loaded_ ? QStringLiteral("No workspace agents enrolled.")
                               : QStringLiteral("Not read yet. Open the screen or press Refresh.");
  }
  return state;
}

QImage CaTopologyWidget::render_image(const QSize& size) const {
  return render_topology(size, view_.scene, camera_for(size), paint_state());
}

std::optional<Pick> CaTopologyWidget::pick_at_point(const QPoint& pos) const {
  if (view_.empty_roster) return std::nullopt;
  const Frame frame = project_scene(view_.scene, camera_for(canvas_->size()), canvas_->width(), canvas_->height(), 0);
  return pick_at(view_.scene, frame, pos.x(), pos.y());
}

// ---------------------------------------------------------------- CanvasDelegate

void CaTopologyWidget::paint_canvas(QPainter& painter, const QSize& size) {
  paint_topology(painter, size, view_.scene, camera_for(size), paint_state());
}

void CaTopologyWidget::canvas_mouse_press(QMouseEvent* event) {
  if (event->button() != Qt::LeftButton) return;
  press_pos_ = event->position().toPoint();
  last_drag_pos_ = *press_pos_;
  dragging_ = false;
}

void CaTopologyWidget::canvas_mouse_move(QMouseEvent* event) {
  const QPoint pos = event->position().toPoint();
  if (press_pos_ && (event->buttons() & Qt::LeftButton)) {
    if (!dragging_ && (pos - *press_pos_).manhattanLength() >= kDragThresholdPx) dragging_ = true;
    if (dragging_) {
      const QPoint delta = pos - last_drag_pos_;
      last_drag_pos_ = pos;
      set_camera(drag_camera(camera_, delta.x(), delta.y()));
      return;
    }
  }
  const std::optional<Pick> hit = pick_at_point(pos);
  const bool changed = hit.has_value() != hover_.has_value() || (hit && hover_ && (hit->id != hover_->id || hit->kind != hover_->kind));
  if (!changed) return;
  hover_ = hit;
  const Mark* mark = hit ? mark_for(view_.graph, *hit) : nullptr;
  readout_label_->setText(mark ? q(mark_readout(*mark)) : QStringLiteral("Hover a node or link."));
  canvas_->setCursor(hit ? Qt::PointingHandCursor : Qt::OpenHandCursor);
  canvas_->update();
}

void CaTopologyWidget::canvas_mouse_release(QMouseEvent* event) {
  if (event->button() != Qt::LeftButton || !press_pos_) return;
  const bool was_drag = dragging_;
  press_pos_.reset();
  dragging_ = false;
  if (was_drag) return;
  if (auto hit = pick_at_point(event->position().toPoint())) activate(*hit, Qt::LeftButton);
}

void CaTopologyWidget::canvas_double_click(QMouseEvent* event) {
  if (event->button() == Qt::LeftButton && !pick_at_point(event->position().toPoint())) reset_camera();
}

void CaTopologyWidget::canvas_wheel(QWheelEvent* event) {
  const double steps = event->angleDelta().y() / 120.0;
  if (steps != 0.0) zoom_by(steps);
  event->accept();
}

void CaTopologyWidget::canvas_context_menu(QContextMenuEvent* event) {
  if (auto hit = pick_at_point(event->pos())) activate(*hit, Qt::RightButton);
  event->accept();
}

void CaTopologyWidget::canvas_key(QKeyEvent* event) {
  switch (event->key()) {
    case Qt::Key_Left: set_camera(drag_camera(camera_, -20, 0)); break;
    case Qt::Key_Right: set_camera(drag_camera(camera_, 20, 0)); break;
    case Qt::Key_Up: set_camera(drag_camera(camera_, 0, -10)); break;
    case Qt::Key_Down: set_camera(drag_camera(camera_, 0, 10)); break;
    case Qt::Key_Plus:
    case Qt::Key_Equal: zoom_by(1); break;
    case Qt::Key_Minus: zoom_by(-1); break;
    case Qt::Key_0: reset_camera(); break;
    case Qt::Key_O: set_orbit(!orbit_); break;
    default: event->ignore(); return;
  }
  event->accept();
}

void CaTopologyWidget::canvas_leave() {
  if (!hover_ || !canvas_) return;
  hover_.reset();
  readout_label_->setText(QStringLiteral("Hover a node or link."));
  canvas_->update();
}

void CaTopologyWidget::canvas_visibility(bool visible) {
  canvas_visible_ = visible && canvas_ != nullptr;
  sync_orbit();
}

}  // namespace rp::dashboard::ca_topology
