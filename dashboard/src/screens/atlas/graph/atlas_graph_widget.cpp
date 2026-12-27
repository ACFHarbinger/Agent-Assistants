#include "atlas_graph_widget.hpp"

#include "screens/atlas/common/atlas_style.hpp"

#include <QEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QResizeEvent>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace rp::dashboard::atlas_graph {

namespace {

constexpr double kKeyPanPx = 56.0;

QString readout_style(bool emphasis) {
  if (emphasis) {
    return QStringLiteral(
        "QLabel { color: @text; background: @surface; border: 1px solid @accent; "
        "border-radius: @radius_sm; padding: @space_xs @space_md; font-weight: 700; font-size: @fs_small; }");
  }
  return QStringLiteral(
      "QLabel { color: @muted; background: @surface; border: 1px solid @border; "
      "border-radius: @radius_sm; padding: @space_xs @space_md; font-size: @fs_small; }");
}

}  // namespace

AtlasGraphWidget::AtlasGraphWidget(QWidget* parent) : QWidget(parent) {
  setObjectName(QStringLiteral("atlasGraphWidget"));
  setMinimumSize(420, 280);
  setMouseTracking(true);
  setFocusPolicy(Qt::StrongFocus);
  summary_ = new QLabel(this);
  summary_->setObjectName(QStringLiteral("atlasGraphSummary"));
  summary_->setText(QStringLiteral("§7 Relationship Graph — waiting for /lore/index…"));
  summary_->setWordWrap(true);
  summary_->setAttribute(Qt::WA_TransparentForMouseEvents, true);
  atlas::set_style(summary_,
      QStringLiteral("QLabel { color: @text; background: @surface; padding: @space_md @space_xl; "
                     "border-bottom: 1px solid @border; font-weight: bold; }"));

  zoom_readout_ = new QLabel(this);
  zoom_readout_->setObjectName(QStringLiteral("atlasGraphZoomReadout"));
  zoom_readout_->setAttribute(Qt::WA_TransparentForMouseEvents, true);
  atlas::set_style(zoom_readout_, readout_style(true));
  zoom_readout_->setToolTip(QStringLiteral(
      "Zoom. Keys: + and - zoom, arrow keys pan, 0 or Home fits the graph, Esc clears the selection."));

  hover_readout_ = new QLabel(this);
  hover_readout_->setObjectName(QStringLiteral("atlasGraphHoverReadout"));
  hover_readout_->setAttribute(Qt::WA_TransparentForMouseEvents, true);
  atlas::set_style(hover_readout_, readout_style(false));
  hover_readout_->setToolTip(QStringLiteral("Name of the node under the pointer."));
  update_readouts();
  ui::follow_theme(this, QStringLiteral("graphLayout"), [this] {
    update_summary_banner();
    update_readouts();
    update();
  });
}

bool AtlasGraphWidget::set_index_json(const std::string& json_text, std::string* error_out) {
  rp::dashboard::atlas_shell::AtlasIndex parsed;
  if (!rp::dashboard::atlas_shell::parse_lore_index_json(json_text, parsed, error_out)) {
    return false;
  }
  owned_index_ = std::move(parsed);
  index_ = &owned_index_;
  path_result_ = {};
  path_node_ids_.clear();
  path_edge_ids_.clear();
  fitted_once_ = false;
  rebuild_layout();
  rebuild_view();
  update();
  return true;
}

void AtlasGraphWidget::set_index(const rp::dashboard::atlas_shell::AtlasIndex* idx) {
  if (idx && idx != &owned_index_) owned_index_ = *idx;
  if (!idx) owned_index_ = {};
  index_ = idx ? &owned_index_ : nullptr;
  path_result_ = {};
  path_node_ids_.clear();
  path_edge_ids_.clear();
  fitted_once_ = false;
  rebuild_layout();
  rebuild_view();
  update();
}

void AtlasGraphWidget::set_filters(const QString& query, bool undecided_only, bool show_mechanics) {
  filter_.query = query.toStdString();
  filter_.undecided_only = undecided_only;
  filter_.show_mechanics = show_mechanics;
  rebuild_view();
  update();
}

void AtlasGraphWidget::set_search_query(const QString& query) {
  set_filters(query, filter_.undecided_only, filter_.show_mechanics);
}

void AtlasGraphWidget::set_undecided_only(bool enabled) {
  set_filters(QString::fromStdString(filter_.query), enabled, filter_.show_mechanics);
}

void AtlasGraphWidget::set_show_mechanics(bool enabled) {
  set_filters(QString::fromStdString(filter_.query), filter_.undecided_only, enabled);
}

void AtlasGraphWidget::set_selected_entity(const QString& id) {
  selected_id_ = id;
  rebuild_labels();
  update();
}

void AtlasGraphWidget::set_highlighted_paths(const PathFindResult& result) {
  path_result_ = result;
  path_node_ids_.clear();
  path_edge_ids_.clear();
  if (path_result_.active()) {
    for (const auto& nid : path_result_.highlighted_node_ids) path_node_ids_.insert(nid);
    for (const auto& eid : path_result_.highlighted_edge_keys) path_edge_ids_.insert(eid);
  }
  rebuild_labels();
  update_summary_banner();
  update();
}

void AtlasGraphWidget::clear_highlighted_paths() {
  if (!path_result_.active() && path_node_ids_.empty() && path_edge_ids_.empty()) return;
  path_result_ = {};
  path_node_ids_.clear();
  path_edge_ids_.clear();
  rebuild_labels();
  update_summary_banner();
  update();
}

bool AtlasGraphWidget::is_path_edge(const GraphLayoutEdge& e) const {
  if (path_edge_ids_.empty()) return false;
  if (!e.key.empty() && path_edge_ids_.find(e.key) != path_edge_ids_.end()) return true;
  if (!e.id.empty() && path_edge_ids_.find(e.id) != path_edge_ids_.end()) return true;
  return false;
}

bool AtlasGraphWidget::is_path_node(const GraphLayoutNode& n) const {
  return !path_node_ids_.empty() && path_node_ids_.find(n.id) != path_node_ids_.end();
}

void AtlasGraphWidget::update_summary_banner() {
  if (!summary_) return;
  if (!index_) {
    summary_->setText(QStringLiteral("§7 Relationship Graph — no index loaded"));
    atlas::set_style(summary_,
        QStringLiteral("QLabel { color: @text; background: @surface; padding: @space_md @space_xl; "
                       "border-bottom: 1px solid @border; font-weight: bold; }"));
    return;
  }
  if (path_result_.active()) {
    const QString border = path_result_.found ? QStringLiteral("@accent") : QStringLiteral("@error");
    const QString bg = path_result_.found ? QStringLiteral("@accent_soft") : QStringLiteral("@error_bg");
    atlas::set_style(summary_,
        QStringLiteral("QLabel { color: @text; background: %1; padding: @space_md @space_xl; "
                       "border-bottom: 2px solid %2; font-weight: bold; }")
            .arg(bg, border));
    summary_->setText(QStringLiteral("§7 Path Finder — %1")
                          .arg(QString::fromStdString(path_result_.summary)));
    const int w = std::max(width(), 200);
    const int h = summary_->hasHeightForWidth() ? summary_->heightForWidth(w)
                                                : summary_->sizeHint().height();
    summary_->setGeometry(0, 0, width(), std::max(h, 32));
    return;
  }
  atlas::set_style(summary_,
      QStringLiteral("QLabel { color: @text; background: @surface; padding: @space_md @space_xl; "
                     "border-bottom: 1px solid @border; font-weight: bold; }"));
  summary_->setText(
      QStringLiteral("§7 Relationship Graph — %1/%2 nodes · %3/%4 edges  ·  "
                     "solid = decided  ·  dashed = open  ·  click a node to inspect")
          .arg(view_.visible_nodes.size())
          .arg(layout_.nodes.size())
          .arg(view_.visible_edges.size())
          .arg(layout_.edges.size()));
  const int w = std::max(width(), 200);
  const int h = summary_->hasHeightForWidth() ? summary_->heightForWidth(w)
                                              : summary_->sizeHint().height();
  summary_->setGeometry(0, 0, width(), std::max(h, 32));
}

void AtlasGraphWidget::rebuild_labels() {
  // Highlighted path edges first, then hovered edge, then edges of the selected/hovered node.
  std::vector<std::size_t> priority;
  if (!path_edge_ids_.empty()) {
    for (std::size_t idx : view_.visible_edges) {
      if (is_path_edge(layout_.edges[idx])) priority.push_back(idx);
    }
  }
  if (hovered_edge_ >= 0) priority.push_back(static_cast<std::size_t>(hovered_edge_));
  const std::string sel = selected_id_.toStdString();
  std::string hov;
  if (hovered_node_ >= 0) hov = layout_.nodes[static_cast<std::size_t>(hovered_node_)].id;
  for (std::size_t idx : view_.visible_edges) {
    const auto& e = layout_.edges[idx];
    if ((!sel.empty() && (e.from == sel || e.to == sel)) ||
        (!hov.empty() && (e.from == hov || e.to == hov))) {
      priority.push_back(idx);
    }
  }
  labels_ = place_edge_labels(layout_, view_, filter_.show_mechanics, LabelMetrics{}, priority);
}

void AtlasGraphWidget::rebuild_layout() {
  if (!index_) {
    layout_ = {};
    return;
  }
  layout_ = layout_graph(*index_);
}

void AtlasGraphWidget::rebuild_view() {
  if (!index_) {
    view_ = {};
    update_summary_banner();
    return;
  }
  apply_graph_filter(*index_, layout_, filter_, view_);
  rebuild_labels();
  update_summary_banner();
}

QPointF AtlasGraphWidget::world_to_view(QPointF world) const {
  return QPointF(world.x() * zoom_ + pan_.x(), world.y() * zoom_ + pan_.y());
}

QPointF AtlasGraphWidget::view_to_world(QPointF view) const {
  const double z = std::max(zoom_, 1e-6);
  return QPointF((view.x() - pan_.x()) / z, (view.y() - pan_.y()) / z);
}

void AtlasGraphWidget::fit_to_window() {
  const double header = summary_ ? static_cast<double>(summary_->height()) : 0.0;
  const GraphCanvasFit fit =
      fit_graph_canvas(layout_.width, layout_.height, 0.0, header, static_cast<double>(width()),
                       static_cast<double>(height()) - header);
  if (!fit.applied) {
    update_readouts();
    return;
  }
  zoom_ = fit.zoom;
  pan_ = QPointF(fit.pan_x, fit.pan_y);
  fitted_once_ = true;
  user_view_ = false;
  update_readouts();
  update();
}

void AtlasGraphWidget::set_zoom(double target) {
  apply_zoom_at(QPointF(width() * 0.5, height() * 0.5),
                std::clamp(target, kGraphMinZoom, kGraphMaxZoom));
}

void AtlasGraphWidget::zoom_in() { set_zoom(zoom_ * 1.18); }

void AtlasGraphWidget::zoom_out() { set_zoom(zoom_ / 1.18); }

void AtlasGraphWidget::apply_zoom_at(QPointF view_pos, double new_zoom) {
  user_view_ = true;
  const QPointF world = view_to_world(view_pos);
  zoom_ = std::clamp(new_zoom, kGraphMinZoom, kGraphMaxZoom);
  pan_ = QPointF(view_pos.x() - world.x() * zoom_, view_pos.y() - world.y() * zoom_);
  update_readouts();
  update();
}

QString AtlasGraphWidget::zoom_readout() const {
  return QString::fromStdString(format_zoom_readout(zoom_));
}

QString AtlasGraphWidget::hover_name() const {
  if (hovered_node_ < 0 || hovered_node_ >= static_cast<int>(layout_.nodes.size())) return {};
  const auto& n = layout_.nodes[static_cast<std::size_t>(hovered_node_)];
  if (!n.display.empty()) return QString::fromStdString(n.display);
  return QString::fromStdString(n.id);
}

void AtlasGraphWidget::update_readouts() {
  if (zoom_readout_) {
    zoom_readout_->setText(zoom_readout());
    zoom_readout_->adjustSize();
    const int margin = 10;
    zoom_readout_->move(std::max(margin, width() - zoom_readout_->width() - margin),
                        std::max(margin, height() - zoom_readout_->height() - margin));
    zoom_readout_->raise();
  }
  if (hover_readout_) {
    const QString name = hover_name();
    const bool named = !name.isEmpty();
    atlas::set_style(hover_readout_, readout_style(named));
    hover_readout_->setText(named ? name : QStringLiteral("Hover a node"));
    hover_readout_->adjustSize();
    const int margin = 10;
    const int top = summary_ ? summary_->height() + 8 : margin;
    int y = height() - hover_readout_->height() - margin;
    if (zoom_readout_ && y + hover_readout_->height() > zoom_readout_->y() &&
        hover_readout_->width() + margin * 2 + zoom_readout_->width() > width()) {
      y = std::max(top, zoom_readout_->y() - hover_readout_->height() - 6);
    }
    hover_readout_->move(margin, std::max(top, y));
    hover_readout_->raise();
  }
}

void AtlasGraphWidget::pan_by_pixels(double dx, double dy) {
  pan_ += QPointF(dx, dy);
  user_view_ = true;
  update_readouts();
  update();
}

void AtlasGraphWidget::resizeEvent(QResizeEvent* event) {
  QWidget::resizeEvent(event);
  if (summary_) {
    const int w = std::max(width(), 200);
    const int h = summary_->hasHeightForWidth() ? summary_->heightForWidth(w)
                                                : summary_->sizeHint().height();
    summary_->setGeometry(0, 0, width(), std::max(h, 32));
  }
  // Keep the graph fitted (the stack resizes hidden pages too) until the user pans or zooms.
  if ((!fitted_once_ || !user_view_) && layout_.width > 1.0) fit_to_window();
  else update_readouts();
}

void AtlasGraphWidget::showEvent(QShowEvent* event) {
  QWidget::showEvent(event);
  if (!user_view_ && layout_.width > 1.0) fit_to_window();
}

void AtlasGraphWidget::mousePressEvent(QMouseEvent* event) {
  last_mouse_ = event->pos();
  if (event->button() == Qt::MiddleButton ||
      (event->button() == Qt::LeftButton && hovered_node_ < 0 && hovered_edge_ < 0)) {
    panning_ = true;
    setCursor(Qt::ClosedHandCursor);
    return;
  }
  if (event->button() == Qt::LeftButton) {
    const QPointF world = view_to_world(event->position());
    const int node = hit_test_node(layout_, view_, world.x(), world.y());
    if (node >= 0) {
      const QString id = QString::fromStdString(layout_.nodes[static_cast<std::size_t>(node)].id);
      set_selected_entity(id);
      emit entity_clicked(id);
      return;
    }
    const int edge = hit_test_edge(layout_, view_, world.x(), world.y());
    if (edge >= 0) {
      const auto& e = layout_.edges[static_cast<std::size_t>(edge)];
      emit edge_clicked(QString::fromStdString(e.key.empty() ? e.id : e.key));
      const QString from = QString::fromStdString(e.from);
      set_selected_entity(from);
      emit entity_clicked(from);
    }
  }
}

void AtlasGraphWidget::mouseMoveEvent(QMouseEvent* event) {
  if (panning_) {
    const QPoint delta = event->pos() - last_mouse_;
    pan_ += QPointF(delta);
    user_view_ = true;
    last_mouse_ = event->pos();
    update();
    return;
  }
  const QPointF world = view_to_world(event->position());
  const int node = hit_test_node(layout_, view_, world.x(), world.y());
  const int edge = (node >= 0) ? -1 : hit_test_edge(layout_, view_, world.x(), world.y());
  if (node != hovered_node_ || edge != hovered_edge_) {
    hovered_node_ = node;
    hovered_edge_ = edge;
    rebuild_labels();
    setCursor(node >= 0 || edge >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
    update_readouts();
    update();
  }
}

void AtlasGraphWidget::mouseReleaseEvent(QMouseEvent* event) {
  if (event->button() == Qt::LeftButton || event->button() == Qt::MiddleButton) {
    panning_ = false;
    unsetCursor();
  }
}

void AtlasGraphWidget::wheelEvent(QWheelEvent* event) {
  const double steps = event->angleDelta().y() / 120.0;
  if (std::abs(steps) < 0.01) return;
  apply_zoom_at(event->position(), zoom_ * std::pow(1.12, steps));
}

void AtlasGraphWidget::leaveEvent(QEvent* event) {
  QWidget::leaveEvent(event);
  hovered_node_ = -1;
  hovered_edge_ = -1;
  panning_ = false;
  rebuild_labels();
  update_readouts();
  update();
}

void AtlasGraphWidget::keyPressEvent(QKeyEvent* event) {
  const double step = (event->modifiers() & Qt::ShiftModifier) ? kKeyPanPx * 3.0 : kKeyPanPx;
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
      pan_by_pixels(-step, 0.0);
      event->accept();
      return;
    case Qt::Key_Right:
      pan_by_pixels(step, 0.0);
      event->accept();
      return;
    case Qt::Key_Up:
      pan_by_pixels(0.0, -step);
      event->accept();
      return;
    case Qt::Key_Down:
      pan_by_pixels(0.0, step);
      event->accept();
      return;
    case Qt::Key_Escape:
      if (!selected_id_.isEmpty()) {
        selected_id_.clear();
        rebuild_labels();
        update();
      }
      event->accept();
      return;
    default:
      QWidget::keyPressEvent(event);
      return;
  }
}

}  // namespace rp::dashboard::atlas_graph
