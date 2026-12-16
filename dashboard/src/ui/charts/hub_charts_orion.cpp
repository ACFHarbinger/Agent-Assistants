#include "ui/charts/hub_charts.hpp"

#include <QEvent>
#include <QHideEvent>
#include <QMouseEvent>
#include <QShowEvent>
#include <QTimer>
#include <QToolTip>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <unordered_map>

#include "ui/charts/hub_charts_detail.hpp"

namespace rp::dashboard::ui {

using namespace detail_hub_charts;

namespace detail_hub_charts {

QColor agent_palette_color(size_t idx, const ChartColors& c) {
  static const std::array<const char*, 6> kDarkSwatches = {
      "#58a6ff", "#a855f7", "#3fb950", "#f59e0b", "#38bdf8", "#f472b6",
  };
  static const std::array<const char*, 6> kLightSwatches = {
      "#1d4ed8", "#7c3aed", "#15803d", "#b45309", "#0369a1", "#be185d",
  };
  return QColor(QString::fromLatin1(c.light ? kLightSwatches[idx % kLightSwatches.size()]
                                            : kDarkSwatches[idx % kDarkSwatches.size()]));
}

}  // namespace detail_hub_charts

namespace {

qreal dist_to_quad(const QPointF& pt, const QPointF& p0, const QPointF& ctrl, const QPointF& p1) {
  qreal best = 1e9;
  constexpr int kSamples = 16;
  for (int i = 0; i <= kSamples; ++i) {
    const QPointF q = quad_point(p0, ctrl, p1, static_cast<qreal>(i) / kSamples);
    const qreal d = std::hypot(pt.x() - q.x(), pt.y() - q.y());
    if (d < best) best = d;
  }
  return best;
}

}  // namespace

// ============================================================================ OrionConstellationWidget

OrionConstellationWidget::OrionConstellationWidget(QWidget* parent) : QWidget(parent) {
  setMouseTracking(true);
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
  setProperty("provenance", provenance_property_value(Provenance::Unknown));

  pulse_timer_ = new QTimer(this);
  pulse_timer_->setObjectName(QStringLiteral("orionPulseTimer"));
  pulse_timer_->setInterval(80);
  connect(pulse_timer_, &QTimer::timeout, this, [this] {
    if (reduced_motion_ || stuck_count() == 0 || !isVisible()) {
      pulse_timer_->stop();
      return;
    }
    pulse_phase_ = std::fmod(pulse_phase_ + 0.14, 6.2831853);
    update();
  });
}

void OrionConstellationWidget::set_graph(const std::vector<OrionNode>& nodes,
                                         const std::vector<OrionEdge>& edges) {
  nodes_ = nodes;
  edges_ = edges;
  hovered_node_ = -1;
  hovered_edge_ = -1;
  setProperty("provenance", provenance_property_value(aggregate_provenance()));
  sync_pulse_timer();
  update();
}

void OrionConstellationWidget::set_window_label(const QString& window) {
  window_label_ = is_valid_window(window) ? window : QStringLiteral("24h");
  update();
}

void OrionConstellationWidget::set_selected_agent(const QString& agent_id) {
  if (selected_agent_ != agent_id) {
    selected_agent_ = agent_id;
    update();
  }
}

void OrionConstellationWidget::set_accent_color(const QColor& color) {
  accent_override_ = color;
  update();
}

void OrionConstellationWidget::set_reduced_motion(bool reduced) {
  if (reduced_motion_ == reduced) return;
  reduced_motion_ = reduced;
  if (reduced_motion_) {
    pulse_phase_ = 0.0;
  }
  sync_pulse_timer();
  update();
}

int OrionConstellationWidget::stuck_count() const {
  int count = 0;
  for (const auto& n : nodes_) {
    if (n.stuck) ++count;
  }
  for (const auto& e : edges_) {
    if (e.stuck) ++count;
  }
  return count;
}

QPointF OrionConstellationWidget::node_center_for_test(const QString& agent_id) const {
  const auto layout = compute_layout();
  for (size_t i = 0; i < nodes_.size() && i < layout.size(); ++i) {
    if (nodes_[i].agent_id == agent_id) return layout[i].center;
  }
  return {};
}

QSize OrionConstellationWidget::sizeHint() const { return {460, 260}; }
QSize OrionConstellationWidget::minimumSizeHint() const { return {300, 210}; }

QRectF OrionConstellationWidget::canvas_rect() const {
  return QRectF(rect()).adjusted(14.0, 40.0, -14.0, -30.0);
}

Provenance OrionConstellationWidget::aggregate_provenance() const {
  bool any_measured = false;
  bool any_estimated = false;
  for (const auto& n : nodes_) {
    if (n.provenance == Provenance::Measured) any_measured = true;
    if (n.provenance == Provenance::Estimated) any_estimated = true;
  }
  for (const auto& e : edges_) {
    if (e.provenance == Provenance::Measured) any_measured = true;
    if (e.provenance == Provenance::Estimated) any_estimated = true;
  }
  if (any_measured && !any_estimated) return Provenance::Measured;
  if (any_estimated || any_measured) return Provenance::Estimated;
  return Provenance::Unknown;
}

void OrionConstellationWidget::sync_pulse_timer() {
  if (!pulse_timer_) return;
  if (!reduced_motion_ && isVisible() && stuck_count() > 0) {
    if (!pulse_timer_->isActive()) pulse_timer_->start();
  } else {
    if (pulse_timer_->isActive()) pulse_timer_->stop();
  }
}

std::vector<OrionConstellationWidget::NodeLayout> OrionConstellationWidget::compute_layout() const {
  std::vector<NodeLayout> out(nodes_.size());
  if (nodes_.empty()) return out;

  const QRectF c = canvas_rect();
  const QPointF center = c.center();
  int64_t max_w = 1;
  size_t hub_idx = 0;
  for (size_t i = 0; i < nodes_.size(); ++i) {
    if (nodes_[i].activity_weight > max_w) {
      max_w = nodes_[i].activity_weight;
      hub_idx = i;
    }
  }
  // Prefer an oversight/lead node as the constellation anchor if present.
  for (size_t i = 0; i < nodes_.size(); ++i) {
    const QString r = nodes_[i].role.toLower();
    if (r.contains(QStringLiteral("lead")) || r.contains(QStringLiteral("captain")) ||
        r.contains(QStringLiteral("mate"))) {
      hub_idx = i;
      break;
    }
  }

  const auto radius_for = [&](const OrionNode& n) -> qreal {
    const double ratio =
        max_w > 0 ? std::clamp(static_cast<double>(n.activity_weight) / static_cast<double>(max_w),
                               0.0, 1.0)
                  : 0.0;
    return 14.0 + ratio * 8.0;
  };

  if (nodes_.size() == 1) {
    out[0] = {center, radius_for(nodes_[0])};
    return out;
  }

  const qreal rx = std::max(54.0, c.width() * 0.37);
  const qreal ry = std::max(44.0, c.height() * 0.35);
  if (nodes_.size() >= 4) {
    out[hub_idx] = {center, radius_for(nodes_[hub_idx]) + 2.0};
    const size_t ring_n = nodes_.size() - 1;
    // Offset ring by 45 degrees when 4 outer nodes so edges run diagonally with
    // generous clearance from top/bottom node labels.
    const double start_angle = (ring_n == 4) ? -0.78539816 : -1.5707963;
    size_t k = 0;
    for (size_t i = 0; i < nodes_.size(); ++i) {
      if (i == hub_idx) continue;
      const double angle =
          start_angle + (6.2831853 * static_cast<double>(k)) / static_cast<double>(ring_n);
      out[i] = {QPointF(center.x() + rx * std::cos(angle), center.y() + ry * std::sin(angle)),
                radius_for(nodes_[i])};
      ++k;
    }
  } else {
    for (size_t i = 0; i < nodes_.size(); ++i) {
      const double angle = -1.5707963 + (6.2831853 * static_cast<double>(i)) /
                                            static_cast<double>(nodes_.size());
      out[i] = {QPointF(center.x() + rx * 0.85 * std::cos(angle),
                        center.y() + ry * 0.85 * std::sin(angle)),
                radius_for(nodes_[i])};
    }
  }
  return out;
}

int OrionConstellationWidget::hit_test_node(const QPointF& pos) const {
  const auto layout = compute_layout();
  for (size_t i = 0; i < layout.size(); ++i) {
    const qreal d = std::hypot(pos.x() - layout[i].center.x(), pos.y() - layout[i].center.y());
    if (d <= layout[i].radius + 6.0) return static_cast<int>(i);
  }
  return -1;
}

int OrionConstellationWidget::hit_test_edge(const QPointF& pos) const {
  if (edges_.empty() || nodes_.empty()) return -1;
  const auto layout = compute_layout();
  std::unordered_map<std::string, size_t> index_of;
  for (size_t i = 0; i < nodes_.size(); ++i) {
    index_of[nodes_[i].agent_id.toStdString()] = i;
  }
  int best_idx = -1;
  qreal best_dist = 10.0;
  for (size_t i = 0; i < edges_.size(); ++i) {
    const auto it_a = index_of.find(edges_[i].from_agent.toStdString());
    const auto it_b = index_of.find(edges_[i].to_agent.toStdString());
    if (it_a == index_of.end() || it_b == index_of.end() || it_a->second == it_b->second) continue;
    const QPointF a = layout[it_a->second].center;
    const QPointF b = layout[it_b->second].center;
    const QPointF ctrl = edge_control_point(a, b, static_cast<int>(i));
    const qreal d = dist_to_quad(pos, a, ctrl, b);
    if (d < best_dist) {
      best_dist = d;
      best_idx = static_cast<int>(i);
    }
  }
  return best_idx;
}

void OrionConstellationWidget::showEvent(QShowEvent* event) {
  QWidget::showEvent(event);
  sync_pulse_timer();
}

void OrionConstellationWidget::hideEvent(QHideEvent* event) {
  QWidget::hideEvent(event);
  if (pulse_timer_ && pulse_timer_->isActive()) pulse_timer_->stop();
}

void OrionConstellationWidget::mousePressEvent(QMouseEvent* event) {
  const int node_idx = hit_test_node(event->position());
  if (node_idx >= 0 && node_idx < static_cast<int>(nodes_.size())) {
    const auto& n = nodes_[static_cast<size_t>(node_idx)];
    if (event->button() == Qt::LeftButton) {
      set_selected_agent(n.agent_id);
      emit agent_clicked(n.agent_id);
      QString summary = QStringLiteral("Agent: %1 (%2)\nProvenance: %3\nActivity weight: %4")
                            .arg(n.display_name, n.agent_id, provenance_label(n.provenance))
                            .arg(n.activity_weight);
      if (!n.role.isEmpty()) summary += QStringLiteral("\nRole: %1").arg(n.role);
      if (n.stuck) {
        summary += QStringLiteral("\nStatus: STUCK — %1")
                       .arg(n.stuck_reason.isEmpty() ? QStringLiteral("Pending/failed work")
                                                     : n.stuck_reason);
      }
      emit timeline_drawer_requested(n.agent_id,
                                     n.display_name.isEmpty() ? n.agent_id : n.display_name,
                                     summary, n.provenance);
      event->accept();
      return;
    }
    if (event->button() == Qt::RightButton) {
      emit agent_filter_requested(n.agent_id);
      event->accept();
      return;
    }
  }

  const int edge_idx = hit_test_edge(event->position());
  if (edge_idx >= 0 && edge_idx < static_cast<int>(edges_.size()) &&
      event->button() == Qt::LeftButton) {
    const auto& e = edges_[static_cast<size_t>(edge_idx)];
    emit edge_clicked(e.from_agent, e.to_agent);
    QString summary = QStringLiteral("Handoff: %1 -> %2\nKind: %3 · Count: %4\nProvenance: %5")
                          .arg(e.from_agent, e.to_agent, e.kind)
                          .arg(e.count)
                          .arg(provenance_label(e.provenance));
    if (e.stuck) summary += QStringLiteral("\nState: STUCK / BLOCKED");
    if (!e.detail.isEmpty()) summary += QStringLiteral("\n%1").arg(e.detail);
    emit timeline_drawer_requested(
        e.from_agent, QStringLiteral("%1 -> %2").arg(e.from_agent, e.to_agent), summary,
        e.provenance);
    event->accept();
    return;
  }

  QWidget::mousePressEvent(event);
}

void OrionConstellationWidget::mouseMoveEvent(QMouseEvent* event) {
  const int node_idx = hit_test_node(event->position());
  const int edge_idx = (node_idx < 0) ? hit_test_edge(event->position()) : -1;
  if (node_idx != hovered_node_ || edge_idx != hovered_edge_) {
    hovered_node_ = node_idx;
    hovered_edge_ = edge_idx;
    setCursor((node_idx >= 0 || edge_idx >= 0) ? Qt::PointingHandCursor : Qt::ArrowCursor);
    update();
  }
  if (node_idx >= 0 && node_idx < static_cast<int>(nodes_.size())) {
    const auto& n = nodes_[static_cast<size_t>(node_idx)];
    QString tip = QStringLiteral("%1 [%2]\nActivity: %3")
                      .arg(n.display_name.isEmpty() ? n.agent_id : n.display_name,
                           provenance_label(n.provenance))
                      .arg(n.activity_weight);
    if (n.stuck) {
      tip += QStringLiteral("\nSTUCK: %1")
                 .arg(n.stuck_reason.isEmpty() ? QStringLiteral("Blocked work") : n.stuck_reason);
    }
    tip += QStringLiteral("\nLeft-click: Timeline drawer · Right-click: Filter Activity");
    QToolTip::showText(event->globalPosition().toPoint(), tip, this);
  } else if (edge_idx >= 0 && edge_idx < static_cast<int>(edges_.size())) {
    const auto& e = edges_[static_cast<size_t>(edge_idx)];
    QString tip = QStringLiteral("%1 -> %2 · %3 %4 [%5]")
                      .arg(e.from_agent, e.to_agent)
                      .arg(e.count)
                      .arg(e.kind, provenance_label(e.provenance));
    if (e.stuck) tip += QStringLiteral("\nSTUCK handoff");
    if (!e.detail.isEmpty()) tip += QStringLiteral("\n%1").arg(e.detail);
    QToolTip::showText(event->globalPosition().toPoint(), tip, this);
  }
}

void OrionConstellationWidget::leaveEvent(QEvent* event) {
  hovered_node_ = -1;
  hovered_edge_ = -1;
  setCursor(Qt::ArrowCursor);
  update();
  QWidget::leaveEvent(event);
}

// ============================================================================ HandoffRibbonWidget


}  // namespace rp::dashboard::ui
