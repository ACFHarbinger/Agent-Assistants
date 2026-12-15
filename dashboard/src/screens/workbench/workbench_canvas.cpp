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

WorkbenchCanvas::WorkbenchCanvas(QWidget* parent) : QGraphicsView(parent) {
  scene_ = new QGraphicsScene(this);
  scene_->setBackgroundBrush(QBrush(QColor("#17141d")));
  setScene(scene_);
  setRenderHint(QPainter::Antialiasing, true);
  setDragMode(QGraphicsView::RubberBandDrag);
  setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
  setViewportUpdateMode(QGraphicsView::BoundingRectViewportUpdate);

  connect(scene_, &QGraphicsScene::selectionChanged, this,
          &WorkbenchCanvas::on_scene_selection_changed);
  connect(this, &WorkbenchCanvas::node_moved, this, [this](const QString&, double, double) {
    if (!rebuilding_) {
      update_all_edges();
      update_all_groups();
    }
  });
}

WorkbenchCanvas::~WorkbenchCanvas() {
  // QGraphicsScene is a QObject child. If it is deleted in ~QObject after this
  // vtable is already QObject, selectionChanged still invokes
  // on_scene_selection_changed and Qt asserts "destructor may have already run".
  rebuilding_ = true;
  if (!scene_) return;
  disconnect(scene_, nullptr, this, nullptr);
  scene_->blockSignals(true);
  node_items_.clear();
  edge_items_.clear();
  group_items_.clear();
  preview_path_ = nullptr;
  scene_->clear();
  setScene(nullptr);
  delete scene_;
  scene_ = nullptr;
}

void WorkbenchCanvas::set_graph(const WorkbenchGraph* graph, const ComponentCatalog* catalog) {
  graph_ = graph;
  catalog_ = catalog;
  rebuild();
}

void WorkbenchCanvas::set_node_statuses(const std::map<std::string, NodeRunState>& statuses) {
  node_statuses_ = statuses;
  for (auto it = node_items_.cbegin(); it != node_items_.cend(); ++it) {
    const auto st_it = node_statuses_.find(it.key().toStdString());
    it.value()->apply_run_state(st_it == node_statuses_.end() ? NodeRunState::Idle : st_it->second);
  }
}

void WorkbenchCanvas::clear_node_statuses() {
  node_statuses_.clear();
  for (auto* item : node_items_) item->apply_run_state(NodeRunState::Idle);
}

NodeRunState WorkbenchCanvas::node_status(const std::string& node_id) const {
  const auto it = node_statuses_.find(node_id);
  return it == node_statuses_.end() ? NodeRunState::Idle : it->second;
}

void WorkbenchCanvas::rebuild() {
  rebuilding_ = true;
  wiring_ = false;
  preview_path_ = nullptr;
  node_items_.clear();
  edge_items_.clear();
  group_items_.clear();
  scene_->clear();

  if (!graph_ || !catalog_) {
    rebuilding_ = false;
    return;
  }

  // Sub-graph group frames (zValue = 0, behind edges and nodes).
  for (const auto& g : graph_->groups) {
    auto* frame = new QGraphicsRectItem();
    QColor fill(QString::fromStdString(g.color.empty() ? "#3a2e52" : g.color));
    fill.setAlpha(60);
    frame->setBrush(fill);
    frame->setPen(QPen(QColor("#8e7ab5"), 1.5, Qt::DashLine));
    frame->setZValue(0);
    frame->setFlags(QGraphicsItem::ItemIsSelectable);
    frame->setData(0, QString::fromStdString(g.id));

    QFont gfont;
    gfont.setPointSize(8);
    gfont.setBold(true);
    auto* lbl = new QGraphicsSimpleTextItem(
        QString::fromStdString(g.label + " (" + g.id + ")"), frame);
    lbl->setFont(gfont);
    lbl->setBrush(QColor("#d4c6eb"));
    lbl->setData(1, QStringLiteral("group_label"));

    scene_->addItem(frame);
    group_items_.insert(QString::fromStdString(g.id), frame);
  }

  for (const auto& n : graph_->nodes) {
    const ComponentSpec* spec = catalog_->find(n.component_id);
    const auto st_it = node_statuses_.find(n.id);
    const NodeRunState st = (st_it == node_statuses_.end()) ? NodeRunState::Idle : st_it->second;
    auto* item = new WorkbenchNodeItem(this, n, spec, graph_->mode, st);
    scene_->addItem(item);
    node_items_.insert(QString::fromStdString(n.id), item);
  }

  for (const auto& e : graph_->edges) {
    auto* path_item = new QGraphicsPathItem();
    path_item->setPen(QPen(QColor("#cbb87c"), 2.0));
    path_item->setZValue(1);
    path_item->setFlags(QGraphicsItem::ItemIsSelectable);
    path_item->setData(0, QString::fromStdString(e.id));
    if (!e.role.empty()) {
      path_item->setToolTip(
          QString::fromStdString(e.role + ": " + e.from_node + " -> " + e.to_node));
    } else {
      path_item->setToolTip(QString::fromStdString(e.from_node + "." + e.from_port + " -> " +
                                                   e.to_node + "." + e.to_port));
    }
    scene_->addItem(path_item);
    edge_items_.insert(QString::fromStdString(e.id), path_item);
  }

  update_all_edges();
  update_all_groups();
  rebuilding_ = false;
}

void WorkbenchCanvas::update_all_edges() {
  if (!graph_) return;
  for (const auto& e : graph_->edges) {
    auto pit = edge_items_.find(QString::fromStdString(e.id));
    auto fit = node_items_.find(QString::fromStdString(e.from_node));
    auto tit = node_items_.find(QString::fromStdString(e.to_node));
    if (pit == edge_items_.end() || fit == node_items_.end() || tit == node_items_.end()) continue;
    const QPointF p1 = fit.value()->output_anchor(e.from_port);
    const QPointF p2 = tit.value()->input_anchor(e.to_port);
    pit.value()->setPath(make_bezier_path(p1, p2, graph_->mode));
  }
}

void WorkbenchCanvas::update_all_groups() {
  if (!graph_) return;
  for (const auto& g : graph_->groups) {
    auto git = group_items_.find(QString::fromStdString(g.id));
    if (git == group_items_.end()) continue;
    QRectF bounds;
    bool first = true;
    for (const auto& nid : g.node_ids) {
      auto nit = node_items_.find(QString::fromStdString(nid));
      if (nit == node_items_.end()) continue;
      const QRectF r = nit.value()->sceneBoundingRect();
      bounds = first ? r : bounds.united(r);
      first = false;
    }
    if (first) {
      git.value()->setVisible(false);
      continue;
    }
    git.value()->setVisible(true);
    const QRectF padded = bounds.adjusted(-18.0, -28.0, 18.0, 18.0);
    git.value()->setRect(padded);
    for (auto* child : git.value()->childItems()) {
      if (child->data(1).toString() == QStringLiteral("group_label")) {
        child->setPos(padded.left() + 8.0, padded.top() + 5.0);
      }
    }
  }
}

void WorkbenchCanvas::select_node(const std::string& node_id) {
  scene_->clearSelection();
  auto it = node_items_.find(QString::fromStdString(node_id));
  if (it != node_items_.end()) it.value()->setSelected(true);
}

void WorkbenchCanvas::select_nodes(const std::vector<std::string>& node_ids) {
  scene_->clearSelection();
  for (const auto& nid : node_ids) {
    auto it = node_items_.find(QString::fromStdString(nid));
    if (it != node_items_.end()) it.value()->setSelected(true);
  }
}

void WorkbenchCanvas::focus_node(const std::string& node_id) {
  select_node(node_id);
  auto it = node_items_.find(QString::fromStdString(node_id));
  if (it != node_items_.end()) centerOn(it.value());
}

void WorkbenchCanvas::fit_all() {
  if (!scene_->items().isEmpty()) {
    fitInView(scene_->itemsBoundingRect().adjusted(-40, -40, 40, 40), Qt::KeepAspectRatio);
  }
}

std::string WorkbenchCanvas::selected_node_id() const {
  for (auto it = node_items_.cbegin(); it != node_items_.cend(); ++it) {
    if (it.value()->isSelected()) return it.key().toStdString();
  }
  return "";
}

std::vector<std::string> WorkbenchCanvas::selected_node_ids() const {
  std::vector<std::string> out;
  for (auto it = node_items_.cbegin(); it != node_items_.cend(); ++it) {
    if (it.value()->isSelected()) out.push_back(it.key().toStdString());
  }
  return out;
}

std::string WorkbenchCanvas::selected_edge_id() const {
  for (auto it = edge_items_.cbegin(); it != edge_items_.cend(); ++it) {
    if (it.value()->isSelected()) return it.key().toStdString();
  }
  return "";
}

std::string WorkbenchCanvas::selected_group_id() const {
  for (auto it = group_items_.cbegin(); it != group_items_.cend(); ++it) {
    if (it.value()->isSelected()) return it.key().toStdString();
  }
  return "";
}

}  // namespace rp::dashboard::workbench
