// Internal helpers shared by the workbench_canvas*.cpp files.
#pragma once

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

#include "screens/workbench/workbench_canvas.hpp"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"

namespace rp::dashboard::workbench {


namespace detail_workbench_canvas {

constexpr double kNodeWidth = 216.0;
constexpr double kHeaderHeight = 30.0;
constexpr double kPortRowHeight = 22.0;
constexpr double kPortRadius = 6.0;

inline QColor kind_color(ComponentKind kind) {
  switch (kind) {
    case ComponentKind::Model: return QColor("#4d82e8");
    case ComponentKind::Layer: return QColor("#3fa97a");
    case ComponentKind::Solver: return QColor("#c9a23b");
    case ComponentKind::Cut: return QColor("#d96472");
    case ComponentKind::Operator: return QColor("#b06fd6");
    case ComponentKind::Optimizer: return QColor("#46aeb8");
  }
  return QColor("#7a7a8c");
}

inline QColor run_state_color(NodeRunState state) {
  switch (state) {
    case NodeRunState::Idle: return QColor("#4a415c");
    case NodeRunState::Queued: return QColor("#e5c07b");
    case NodeRunState::Running: return QColor("#61afef");
    case NodeRunState::Done: return QColor("#45c486");
    case NodeRunState::Failed: return QColor("#e06c75");
    case NodeRunState::Cancelled: return QColor("#8a8299");
  }
  return QColor("#4a415c");
}

inline QString run_state_badge_text(NodeRunState state) {
  switch (state) {
    case NodeRunState::Idle: return QString();
    case NodeRunState::Queued: return QStringLiteral("QUEUED");
    case NodeRunState::Running: return QStringLiteral("RUN");
    case NodeRunState::Done: return QStringLiteral("DONE");
    case NodeRunState::Failed: return QStringLiteral("FAIL");
    case NodeRunState::Cancelled: return QStringLiteral("STOP");
  }
  return QString();
}

inline QPainterPath make_bezier_path(const QPointF& a, const QPointF& b, WorkbenchMode mode) {
  QPainterPath path(a);
  if (mode == WorkbenchMode::MlModel) {
    const double dx = std::max(45.0, std::abs(b.x() - a.x()) * 0.5);
    path.cubicTo(QPointF(a.x() + dx, a.y()), QPointF(b.x() - dx, b.y()), b);
  } else {
    const double dy = std::max(45.0, std::abs(b.y() - a.y()) * 0.5);
    path.cubicTo(QPointF(a.x(), a.y() + dy), QPointF(b.x(), b.y() - dy), b);
  }
  return path;
}

class PortPinItem : public QGraphicsEllipseItem {
 public:
  PortPinItem(WorkbenchCanvas* canvas, std::string node_id, std::string port_name, bool is_output,
              const QColor& color, QGraphicsItem* parent)
      : QGraphicsEllipseItem(-kPortRadius, -kPortRadius, kPortRadius * 2.0, kPortRadius * 2.0,
                             parent),
        canvas_(canvas),
        node_id_(std::move(node_id)),
        port_name_(std::move(port_name)),
        is_output_(is_output) {
    setBrush(color);
    setPen(QPen(QColor("#f0ece4"), 1.2));
    setZValue(4);
    setAcceptHoverEvents(true);
    setCursor(Qt::CrossCursor);
  }

  const std::string& node_id() const { return node_id_; }
  const std::string& port_name() const { return port_name_; }
  bool is_output() const { return is_output_; }

 protected:
  void mousePressEvent(QGraphicsSceneMouseEvent* event) override {
    if (event->button() == Qt::LeftButton && is_output_ && canvas_) {
      canvas_->begin_wire_drag(node_id_, port_name_, scenePos());
      event->accept();
      return;
    }
    QGraphicsEllipseItem::mousePressEvent(event);
  }

 private:
  WorkbenchCanvas* canvas_ = nullptr;
  std::string node_id_;
  std::string port_name_;
  bool is_output_ = false;
};

}  // namespace detail_workbench_canvas
using namespace detail_workbench_canvas;

// Forward-declared in workbench_canvas.hpp; shared by workbench_canvas*.cpp.
class WorkbenchNodeItem : public QGraphicsRectItem {
 public:
  WorkbenchNodeItem(WorkbenchCanvas* canvas, const GraphNode& node, const ComponentSpec* spec,
                    WorkbenchMode mode, NodeRunState run_state)
      : canvas_(canvas), node_id_(node.id), mode_(mode), run_state_(run_state) {
    std::vector<PortSpec> in_ports;
    std::vector<PortSpec> out_ports;
    if (spec && mode == WorkbenchMode::MlModel) {
      for (const auto& p : spec->ports) {
        if (p.direction == PortDirection::In) {
          in_ports.push_back(p);
        } else {
          out_ports.push_back(p);
        }
      }
    }

    const int rows = (mode == WorkbenchMode::MlModel)
                         ? std::max(1, static_cast<int>(std::max(in_ports.size(), out_ports.size())))
                         : 1;
    const double body_h = 24.0 + static_cast<double>(rows) * kPortRowHeight + 10.0;
    const double total_h = kHeaderHeight + body_h;

    setRect(0.0, 0.0, kNodeWidth, total_h);
    setPos(node.x, node.y);
    setFlags(QGraphicsItem::ItemIsMovable | QGraphicsItem::ItemIsSelectable |
             QGraphicsItem::ItemSendsGeometryChanges);
    setZValue(2);

    const QColor hdr_color = spec ? kind_color(spec->kind) : QColor("#8f3f4a");
    setBrush(QBrush(QColor("#241f2e")));

    // Header strip.
    auto* hdr = new QGraphicsRectItem(0.0, 0.0, kNodeWidth, kHeaderHeight, this);
    hdr->setBrush(hdr_color);
    hdr->setPen(Qt::NoPen);

    QFont title_font;
    title_font.setPointSize(9);
    title_font.setBold(true);
    auto* title = new QGraphicsSimpleTextItem(QString::fromStdString(node.label), hdr);
    title->setFont(title_font);
    title->setBrush(QColor("#110f17"));
    title->setPos(8.0, 6.0);

    // Live per-node run status pill on right side of header.
    status_pill_ = new QGraphicsRectItem(kNodeWidth - 54.0, 5.0, 48.0, 20.0, hdr);
    status_pill_->setPen(Qt::NoPen);
    QFont pill_font;
    pill_font.setPointSize(7);
    pill_font.setBold(true);
    status_text_ = new QGraphicsSimpleTextItem(status_pill_);
    status_text_->setFont(pill_font);
    status_text_->setBrush(QColor("#110f17"));
    apply_run_state(run_state_);

    // Kind + id sub-line.
    QFont sub_font;
    sub_font.setPointSize(8);
    const std::string sub_str =
        (spec ? kind_to_string(spec->kind) : "unknown") + " · " + node.id;
    auto* sub = new QGraphicsSimpleTextItem(QString::fromStdString(sub_str), this);
    sub->setFont(sub_font);
    sub->setBrush(QColor("#a89fb8"));
    sub->setPos(8.0, kHeaderHeight + 4.0);

    if (mode == WorkbenchMode::MlModel) {
      for (std::size_t i = 0; i < in_ports.size(); ++i) {
        const double py = kHeaderHeight + 28.0 + static_cast<double>(i) * kPortRowHeight;
        auto* pin = new PortPinItem(canvas_, node.id, in_ports[i].name, false, QColor("#67b8de"),
                                    this);
        pin->setPos(0.0, py);
        pin->setToolTip(QString::fromStdString("in " + in_ports[i].name + " (" +
                                               in_ports[i].dtype + ")"));
        in_pins_[QString::fromStdString(in_ports[i].name)] = pin;

        auto* lbl = new QGraphicsSimpleTextItem(QString::fromStdString(in_ports[i].name), this);
        lbl->setFont(sub_font);
        lbl->setBrush(QColor("#dcd6e6"));
        lbl->setPos(11.0, py - 7.0);
      }
      for (std::size_t i = 0; i < out_ports.size(); ++i) {
        const double py = kHeaderHeight + 28.0 + static_cast<double>(i) * kPortRowHeight;
        auto* pin = new PortPinItem(canvas_, node.id, out_ports[i].name, true, QColor("#d4af37"),
                                    this);
        pin->setPos(kNodeWidth, py);
        pin->setToolTip(QString::fromStdString("out " + out_ports[i].name + " (" +
                                               out_ports[i].dtype + ")"));
        out_pins_[QString::fromStdString(out_ports[i].name)] = pin;

        auto* lbl = new QGraphicsSimpleTextItem(QString::fromStdString(out_ports[i].name), this);
        lbl->setFont(sub_font);
        lbl->setBrush(QColor("#dcd6e6"));
        lbl->setPos(kNodeWidth - 11.0 - lbl->boundingRect().width(), py - 7.0);
      }
    } else {
      auto* top_pin = new PortPinItem(canvas_, node.id, "", false, QColor("#67b8de"), this);
      top_pin->setPos(kNodeWidth * 0.5, 0.0);
      top_pin->setToolTip(QStringLiteral("Attach target (composition link, no tensor port)"));
      solver_in_pin_ = top_pin;

      if (spec &&
          (spec->kind == ComponentKind::Solver || spec->kind == ComponentKind::Optimizer)) {
        auto* bot_pin = new PortPinItem(canvas_, node.id, "", true, QColor("#d4af37"), this);
        bot_pin->setPos(kNodeWidth * 0.5, total_h);
        bot_pin->setToolTip(QStringLiteral("Drag to attach cut / operator / optimizer / solver"));
        solver_out_pin_ = bot_pin;
      }
    }
  }

  const std::string& node_id() const { return node_id_; }

  void apply_run_state(NodeRunState st) {
    run_state_ = st;
    const QString txt = run_state_badge_text(st);
    if (status_pill_ && status_text_) {
      if (txt.isEmpty()) {
        status_pill_->setVisible(false);
      } else {
        status_pill_->setVisible(true);
        status_pill_->setBrush(run_state_color(st));
        status_text_->setText(txt);
        const double tx = (48.0 - status_text_->boundingRect().width()) * 0.5;
        status_text_->setPos(kNodeWidth - 54.0 + std::max(2.0, tx), 8.0);
      }
    }
    update_border_pen();
  }

  QPointF output_anchor(const std::string& port_name) const {
    if (mode_ == WorkbenchMode::Solver) {
      if (solver_out_pin_) return solver_out_pin_->scenePos();
      return scenePos() + QPointF(rect().width() * 0.5, rect().height());
    }
    auto it = out_pins_.find(QString::fromStdString(port_name));
    if (it != out_pins_.end()) return it.value()->scenePos();
    return scenePos() + QPointF(rect().width(), rect().height() * 0.5);
  }

  QPointF input_anchor(const std::string& port_name) const {
    if (mode_ == WorkbenchMode::Solver) {
      if (solver_in_pin_) return solver_in_pin_->scenePos();
      return scenePos() + QPointF(rect().width() * 0.5, 0.0);
    }
    auto it = in_pins_.find(QString::fromStdString(port_name));
    if (it != in_pins_.end()) return it.value()->scenePos();
    return scenePos() + QPointF(0.0, rect().height() * 0.5);
  }

  PortPinItem* hit_input_pin(const QPointF& scene_pt) const {
    auto check_pin = [&](PortPinItem* pin) {
      if (!pin) return false;
      const QPointF d = pin->scenePos() - scene_pt;
      return (d.x() * d.x() + d.y() * d.y()) <= (kPortRadius * 2.5) * (kPortRadius * 2.5);
    };
    if (mode_ == WorkbenchMode::Solver) {
      return check_pin(solver_in_pin_) ? solver_in_pin_ : nullptr;
    }
    for (auto* pin : in_pins_) {
      if (check_pin(pin)) return pin;
    }
    return nullptr;
  }

 protected:
  void mousePressEvent(QGraphicsSceneMouseEvent* event) override {
    if (event->button() == Qt::LeftButton && canvas_) {
      emit canvas_->node_drag_started();
    }
    QGraphicsRectItem::mousePressEvent(event);
  }

  QVariant itemChange(GraphicsItemChange change, const QVariant& value) override {
    if (change == ItemPositionHasChanged && canvas_) {
      const QPointF p = value.toPointF();
      emit canvas_->node_moved(QString::fromStdString(node_id_), p.x(), p.y());
    }
    if (change == ItemSelectedHasChanged) {
      update_border_pen();
    }
    return QGraphicsRectItem::itemChange(change, value);
  }

 private:
  void update_border_pen() {
    if (isSelected()) {
      setPen(QPen(QColor("#d4af37"), 2.2));
    } else if (run_state_ != NodeRunState::Idle) {
      setPen(QPen(run_state_color(run_state_), 2.0));
    } else {
      setPen(QPen(QColor("#4a415c"), 1.4));
    }
  }

  WorkbenchCanvas* canvas_ = nullptr;
  std::string node_id_;
  WorkbenchMode mode_ = WorkbenchMode::MlModel;
  NodeRunState run_state_ = NodeRunState::Idle;
  QGraphicsRectItem* status_pill_ = nullptr;
  QGraphicsSimpleTextItem* status_text_ = nullptr;
  QMap<QString, PortPinItem*> in_pins_;
  QMap<QString, PortPinItem*> out_pins_;
  PortPinItem* solver_in_pin_ = nullptr;
  PortPinItem* solver_out_pin_ = nullptr;
};


}  // namespace rp::dashboard::workbench

#pragma GCC diagnostic pop
