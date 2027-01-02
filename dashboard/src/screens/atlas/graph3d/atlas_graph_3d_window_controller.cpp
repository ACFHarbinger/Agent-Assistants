// Graph3DController: filters, selection, camera motion and scene rebuild.
#include "screens/atlas/graph3d/atlas_graph_3d_window.hpp"

#include <QCloseEvent>
#include <QColor>
#include <QFileInfo>
#include <QFont>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QImageReader>
#include <QKeySequence>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPushButton>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlError>
#include <QQuickWidget>
#include <QRadialGradient>
#include <QShortcut>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <QVariantMap>

#include <algorithm>
#include <cmath>
#include <utility>

#include "net/api_client.hpp"

namespace rp::dashboard::atlas_graph_3d {

namespace {

constexpr double kFlyDurationMs = 320.0;

QColor edge_style_color(const std::string& style) {
  if (style == "dashed") return QColor("#f7a54a");
  if (style == "bidirectional") return QColor("#5ee2b0");
  if (style == "undirected") return QColor("#cba4ff");
  return QColor("#e8d5b8");
}

}  // namespace

// ===========================================================================
// Graph3DController
// ===========================================================================
Graph3DController::Graph3DController(QObject* parent) : QObject(parent) {
  register_graph_3d_qml_types();

  solid_bg_ = new EdgeRibbonGeometry();
  dashed_bg_ = new EdgeRibbonGeometry();
  bidir_bg_ = new EdgeRibbonGeometry();
  undir_bg_ = new EdgeRibbonGeometry();
  solid_active_ = new EdgeRibbonGeometry();
  dashed_active_ = new EdgeRibbonGeometry();
  bidir_active_ = new EdgeRibbonGeometry();
  undir_active_ = new EdgeRibbonGeometry();

  solid_bg_->setParent(this);
  dashed_bg_->setParent(this);
  bidir_bg_->setParent(this);
  undir_bg_->setParent(this);
  solid_active_->setParent(this);
  dashed_active_->setParent(this);
  bidir_active_->setParent(this);
  undir_active_->setParent(this);

  anim_timer_.setInterval(16);
  connect(&anim_timer_, &QTimer::timeout, this, &Graph3DController::on_anim_tick);
}

void Graph3DController::set_index(const rp::dashboard::atlas_shell::AtlasIndex& index) {
  // The first scene published for the new index must not reuse images from the old one.
  portrait_cache_.clear();
  filter_.hovered_id.clear();
  if (std::exchange(flying_, false)) emit camera_nudged();
  index_ = index;
  layout_ = layout_graph_3d(index_);
  ++texture_rev_;
  rebuild_scene();
}

void Graph3DController::set_filters(const QString& query, bool undecided_only,
                                    bool show_mechanics) {
  filter_.query = query.toStdString();
  filter_.undecided_only = undecided_only;
  filter_.show_mechanics = show_mechanics;
  rebuild_scene();
}

void Graph3DController::set_safe_share(bool safe_share) {
  if (safe_share_ == safe_share) return;
  safe_share_ = safe_share;
  clear_portraits();
}

void Graph3DController::set_selected_id(const QString& id) {
  const std::string next = id.toStdString();
  if (filter_.selected_id == next) return;
  if (std::exchange(flying_, false)) emit camera_nudged();
  set_auto_orbit(false);
  filter_.selected_id = next;
  refresh_node_textures();
  rebuild_scene();
}

void Graph3DController::set_reduced_motion(bool reduced) {
  if (reduced_motion_ == reduced) return;
  reduced_motion_ = reduced;
  if (reduced_motion_) {
    auto_orbit_ = false;
    if (flying_) {
      flying_ = false;
      camera_ = fly_to_;
      ++camera_rev_;
      emit camera_changed();
    }
    anim_timer_.stop();
  }
  emit motion_changed();
}

void Graph3DController::set_auto_orbit(bool enabled) {
  const bool next = enabled && !reduced_motion_;
  if (auto_orbit_ == next) return;
  auto_orbit_ = next;
  if (auto_orbit_ && !anim_timer_.isActive()) {
    anim_timer_.start();
  } else if (!auto_orbit_ && !flying_) {
    anim_timer_.stop();
  }
  emit motion_changed();
}

void Graph3DController::refresh_node_textures() { ++texture_rev_; }

QVector3D Graph3DController::cam_pos() const {
  const Vec3 e = camera_.eye_position();
  return QVector3D(static_cast<float>(e.x), static_cast<float>(e.y), static_cast<float>(e.z));
}

void Graph3DController::orbitBy(double delta_yaw_deg, double delta_pitch_deg) {
  flying_ = false;
  set_auto_orbit(false);
  camera_.orbit_by(delta_yaw_deg, delta_pitch_deg);
  ++camera_rev_;
  emit camera_changed();
  emit camera_nudged();
}

void Graph3DController::panBy(double dx_pixels, double dy_pixels, double viewport_height) {
  flying_ = false;
  set_auto_orbit(false);
  camera_.pan_by(dx_pixels, dy_pixels, viewport_height);
  ++camera_rev_;
  emit camera_changed();
  emit camera_nudged();
}

void Graph3DController::zoomBy(double scale_factor) {
  flying_ = false;
  set_auto_orbit(false);
  camera_.zoom_by(scale_factor);
  ++camera_rev_;
  emit camera_changed();
  emit camera_nudged();
}

void Graph3DController::resetCamera() {
  OrbitCamera3D dest;
  dest.reset();
  start_fly_to(dest);
}

void Graph3DController::applyCameraPreset(int preset, double viewport_aspect) {
  if (preset < static_cast<int>(CameraPreset::Reset) ||
      preset > static_cast<int>(CameraPreset::Top)) {
    return;
  }
  const OrbitCamera3D dest =
      camera_for_preset(static_cast<CameraPreset>(preset), layout_, viewport_aspect);
  start_fly_to(dest);
}

void Graph3DController::set_labels_visible(bool visible) {
  if (labels_visible_ == visible) return;
  labels_visible_ = visible;
  emit labels_visibility_changed();
}

void Graph3DController::set_empty_message(const QString& message) {
  if (empty_message_ == message) return;
  empty_message_ = message;
  emit empty_message_changed();
}

void Graph3DController::focusSelected() {
  if (filter_.selected_id.empty()) {
    resetCamera();
    return;
  }
  focusNode(QString::fromStdString(filter_.selected_id));
}

void Graph3DController::focusNode(const QString& id) {
  const int idx = find_node_3d_index(layout_, id.toStdString());
  if (idx < 0) return;
  emit camera_nudged();
  OrbitCamera3D dest = camera_;
  dest.focus_on(layout_.nodes[static_cast<std::size_t>(idx)].position, 340.0);
  start_fly_to(dest);
}

QString Graph3DController::parse_picked_node_id(const QString& object_name) {
  static const QString kPrefix = QStringLiteral("node:");
  if (object_name.startsWith(kPrefix)) {
    return object_name.mid(kPrefix.size());
  }
  return {};
}

void Graph3DController::selectFromPick(const QString& object_name) {
  const QString id = parse_picked_node_id(object_name);
  // A click can interrupt a preset even when there is no selection change.
  if (std::exchange(flying_, false)) emit camera_nudged();
  set_auto_orbit(false);
  if (id.isEmpty()) {
    const bool had_selection = !filter_.selected_id.empty();
    if (!had_selection && filter_.hovered_id.empty()) return;
    filter_.hovered_id.clear();
    filter_.selected_id.clear();
    refresh_node_textures();
    rebuild_scene();
    if (had_selection) emit selection_cleared_by_user();
    return;
  }
  set_selected_id(id);
  emit node_selected_by_user(id);
}

void Graph3DController::focusFromPick(const QString& object_name) {
  const QString id = parse_picked_node_id(object_name);
  if (id.isEmpty()) return;
  set_selected_id(id);
  focusNode(id);
  emit node_selected_by_user(id);
}

void Graph3DController::hoverFromPick(const QString& object_name) {
  const std::string next = parse_picked_node_id(object_name).toStdString();
  if (filter_.hovered_id == next) return;
  filter_.hovered_id = next;
  rebuild_scene();
}

void Graph3DController::start_fly_to(const OrbitCamera3D& destination) {
  set_auto_orbit(false);
  if (reduced_motion_) {
    flying_ = false;
    camera_ = destination;
    ++camera_rev_;
    emit camera_changed();
    return;
  }
  fly_from_ = camera_;
  fly_to_ = destination;
  flying_ = true;
  fly_clock_.restart();
  if (!anim_timer_.isActive()) anim_timer_.start();
}

void Graph3DController::on_anim_tick() {
  bool dirty = false;
  if (flying_) {
    const double t = static_cast<double>(fly_clock_.elapsed()) / kFlyDurationMs;
    camera_ = lerp_camera(fly_from_, fly_to_, t, reduced_motion_);
    if (t >= 1.0) flying_ = false;
    dirty = true;
  } else if (auto_orbit_ && !reduced_motion_) {
    // 6 deg/sec gentle orbital drift (16ms * 6 / 1000 = 0.096 deg/frame).
    camera_.orbit_by(0.096, 0.0);
    dirty = true;
  }

  if (dirty) {
    ++camera_rev_;
    emit camera_changed();
  }
  if (!flying_ && !auto_orbit_) {
    anim_timer_.stop();
  }
}

void Graph3DController::rebuild_scene() {
  apply_graph_3d_filter(index_, layout_, filter_, view_state_);

  // 1. Build 8 batched 3D ribbon geometries (4 §7 styles x active/background buckets).
  std::vector<RibbonCurveSpec> solid_bg, dashed_bg, bidir_bg, undir_bg;
  std::vector<RibbonCurveSpec> solid_act, dashed_act, bidir_act, undir_act;

  active_edge_labels_model_.clear();

  for (std::size_t ei : view_state_.visible_edges) {
    const auto& e = layout_.edges[ei];
    const bool active = view_state_.edge_is_incident[ei];
    RibbonCurveSpec spec;
    spec.p0 = e.p0;
    spec.ctrl = e.ctrl;
    spec.p1 = e.p1;
    spec.dashed = (e.style == "dashed");
    spec.bidirectional = (e.style == "bidirectional");

    auto& bucket = [&]() -> std::vector<RibbonCurveSpec>& {
      if (e.style == "dashed") return active ? dashed_act : dashed_bg;
      if (e.style == "bidirectional") return active ? bidir_act : bidir_bg;
      if (e.style == "undirected") return active ? undir_act : undir_bg;
      return active ? solid_act : solid_bg;
    }();
    bucket.push_back(spec);

    // Emit screen-space 1-hop edge labels ONLY for active/incident edges whose label is
    // non-empty after Rule 4 mechanics stripping. Stagger `t` so incident hubs never pile up.
    if (active) {
      const std::string lbl = edge_display_label(e, filter_.show_mechanics);
      if (!lbl.empty()) {
        static constexpr double kStaggerT[] = {0.50, 0.34, 0.66, 0.42, 0.58, 0.28, 0.72};
        static constexpr double kStaggerY[] = {12.0, -18.0, 34.0, -34.0, 4.0};
        const std::size_t rank = static_cast<std::size_t>(active_edge_labels_model_.size());
        const double t_sample = kStaggerT[rank % (sizeof(kStaggerT) / sizeof(kStaggerT[0]))];
        const Vec3 mid = eval_edge_3d(e, t_sample);
        const double y_stagger = kStaggerY[rank % (sizeof(kStaggerY) / sizeof(kStaggerY[0]))];
        QVariantMap em;
        em.insert(QStringLiteral("x"), mid.x);
        em.insert(QStringLiteral("y"), mid.y + y_stagger);
        em.insert(QStringLiteral("z"), mid.z);
        em.insert(QStringLiteral("text"), QString::fromStdString(lbl));
        em.insert(QStringLiteral("color"), edge_style_color(e.style).name());
        active_edge_labels_model_.push_back(em);
      }
    }
  }

  solid_bg_->set_curves(solid_bg, 1.05f);
  dashed_bg_->set_curves(dashed_bg, 1.10f);
  bidir_bg_->set_curves(bidir_bg, 0.95f);
  undir_bg_->set_curves(undir_bg, 1.05f);
  solid_active_->set_curves(solid_act, 1.75f);
  dashed_active_->set_curves(dashed_act, 1.75f);
  bidir_active_->set_curves(bidir_act, 1.55f);
  undir_active_->set_curves(undir_act, 1.75f);

  // 2. Build QML node list for pickable billboard discs + 2D projected nameplates.
  nodes_model_.clear();
  nodes_model_.reserve(static_cast<qsizetype>(view_state_.visible_nodes.size()));
  for (std::size_t ni : view_state_.visible_nodes) {
    const auto& n = layout_.nodes[ni];
    const QString nid = QString::fromStdString(n.id);
    const bool is_sel = (!filter_.selected_id.empty() &&
                         (n.id == filter_.selected_id || n.mermaid_id == filter_.selected_id));
    const bool is_hov = (!filter_.hovered_id.empty() &&
                         (n.id == filter_.hovered_id || n.mermaid_id == filter_.hovered_id));

    QString label = QString::fromStdString(n.display);
    if (n.confidence_visual == ConfidenceVisual::Inferred) {
      label = QStringLiteral("~ ") + label;
    } else if (n.confidence_visual == ConfidenceVisual::Open &&
               !label.contains(QChar('?'))) {
      label += QStringLiteral(" (?)");
    }

    QVariantMap nm;
    nm.insert(QStringLiteral("id"), nid);
    nm.insert(QStringLiteral("display"), QString::fromStdString(n.display));
    nm.insert(QStringLiteral("labelText"), label);
    nm.insert(QStringLiteral("accentHex"), QString::fromStdString(n.accent_hex));
    nm.insert(QStringLiteral("x"), n.position.x);
    nm.insert(QStringLiteral("y"), n.position.y);
    nm.insert(QStringLiteral("z"), n.position.z);
    nm.insert(QStringLiteral("radius"), n.radius);
    nm.insert(QStringLiteral("opacity"), view_state_.node_opacity[ni]);
    nm.insert(QStringLiteral("selected"), is_sel);
    nm.insert(QStringLiteral("hovered"), is_hov);
    nm.insert(QStringLiteral("neighbor"), static_cast<bool>(view_state_.node_is_neighbor[ni]));
    nm.insert(QStringLiteral("textureRev"), texture_rev_);
    nodes_model_.push_back(nm);
  }

  emit scene_changed();
}

}  // namespace rp::dashboard::atlas_graph_3d
