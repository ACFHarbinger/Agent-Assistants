// QML type registration, turntable plinth geometry and the viewer controller.
#include "screens/atlas/buildings/atlas_building_viewer.hpp"

#include <QCloseEvent>
#include <QColor>
#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickWidget>
#include <QScrollArea>
#include <QShortcut>
#include <QSignalBlocker>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <utility>
#include <vector>

namespace rp::dashboard::atlas_buildings {

namespace {

constexpr float kPiF = 3.14159265358979323846f;
constexpr double kFlyDurationMs = 280.0;

struct VertexPN {
  float x, y, z;
  float nx, ny, nz;
};

void push_quad(std::vector<VertexPN>& verts, const QVector3D& a, const QVector3D& b,
               const QVector3D& c, const QVector3D& d, const QVector3D& n) {
  const VertexPN va{a.x(), a.y(), a.z(), n.x(), n.y(), n.z()};
  const VertexPN vb{b.x(), b.y(), b.z(), n.x(), n.y(), n.z()};
  const VertexPN vc{c.x(), c.y(), c.z(), n.x(), n.y(), n.z()};
  const VertexPN vd{d.x(), d.y(), d.z(), n.x(), n.y(), n.z()};
  verts.push_back(va);
  verts.push_back(vb);
  verts.push_back(vc);
  verts.push_back(va);
  verts.push_back(vc);
  verts.push_back(vd);
}

}  // namespace

void register_building_viewer_qml_types() {
  static std::once_flag once;
  std::call_once(once, []() {
    qmlRegisterType<TurntablePlinthGeometry>("RoguePlay.AtlasBuildings3D", 1, 0,
                                             "TurntablePlinthGeometry");
  });
}

// ===========================================================================
// TurntablePlinthGeometry
// ===========================================================================
TurntablePlinthGeometry::TurntablePlinthGeometry(QQuick3DObject* parent)
    : QQuick3DGeometry(parent) {
  rebuild();
}

void TurntablePlinthGeometry::set_radius(float r) {
  const float clamped = std::max(1.0f, r);
  if (std::abs(radius_ - clamped) < 0.01f) return;
  radius_ = clamped;
  rebuild();
  emit geometry_changed();
}

void TurntablePlinthGeometry::set_plinth_y(float y) {
  if (std::abs(plinth_y_ - y) < 0.001f) return;
  plinth_y_ = y;
  rebuild();
  emit geometry_changed();
}

void TurntablePlinthGeometry::rebuild() {
  std::vector<VertexPN> verts;
  const QVector3D up(0.f, 1.f, 0.f);
  const float thick = std::max(0.03f, radius_ * 0.012f);

  auto add_ring = [&](float r, float hw, int segs) {
    const float r0 = std::max(0.05f, r - hw);
    const float r1 = r + hw;
    for (int i = 0; i < segs; ++i) {
      const float a0 = (2.0f * kPiF * static_cast<float>(i)) / static_cast<float>(segs);
      const float a1 = (2.0f * kPiF * static_cast<float>(i + 1)) / static_cast<float>(segs);
      push_quad(verts, QVector3D(r0 * std::cos(a0), plinth_y_, r0 * std::sin(a0)),
                QVector3D(r1 * std::cos(a0), plinth_y_, r1 * std::sin(a0)),
                QVector3D(r1 * std::cos(a1), plinth_y_, r1 * std::sin(a1)),
                QVector3D(r0 * std::cos(a1), plinth_y_, r0 * std::sin(a1)), up);
    }
  };

  add_ring(radius_, thick * 1.35f, 80);
  add_ring(radius_ * 0.72f, thick * 0.75f, 64);
  add_ring(radius_ * 0.40f, thick * 0.65f, 48);

  // 12 radial turntable spokes.
  for (int s = 0; s < 12; ++s) {
    const float a = (2.0f * kPiF * static_cast<float>(s)) / 12.0f;
    const QVector3D dir(std::cos(a), 0.f, std::sin(a));
    const QVector3D perp(-std::sin(a), 0.f, std::cos(a));
    const float hw = thick * 0.45f;
    const QVector3D p0 = dir * (radius_ * 0.12f) + QVector3D(0.f, plinth_y_, 0.f);
    const QVector3D p1 = dir * radius_ + QVector3D(0.f, plinth_y_, 0.f);
    push_quad(verts, p0 - perp * hw, p0 + perp * hw, p1 + perp * hw, p1 - perp * hw, up);
  }

  clear();
  setPrimitiveType(QQuick3DGeometry::PrimitiveType::Triangles);
  setStride(sizeof(VertexPN));
  addAttribute(QQuick3DGeometry::Attribute::PositionSemantic, 0,
               QQuick3DGeometry::Attribute::F32Type);
  addAttribute(QQuick3DGeometry::Attribute::NormalSemantic, 3 * sizeof(float),
               QQuick3DGeometry::Attribute::F32Type);

  QByteArray data(static_cast<qsizetype>(verts.size() * sizeof(VertexPN)), Qt::Uninitialized);
  std::memcpy(data.data(), verts.data(), verts.size() * sizeof(VertexPN));
  setVertexData(data);
  setBounds(QVector3D(-radius_, plinth_y_ - 0.1f, -radius_),
            QVector3D(radius_, plinth_y_ + 0.1f, radius_));
  update();
}

// ===========================================================================
// BuildingViewerController
// ===========================================================================
BuildingViewerController::BuildingViewerController(QObject* parent) : QObject(parent) {
  register_building_viewer_qml_types();
  placeholder_headline_ = QStringLiteral("No 3D building model linked yet");
  placeholder_hint_ = QStringLiteral("$ROGUE_PLAY_DATA/atlas/models/<region>/");
  placeholder_status_ =
      QStringLiteral("Atlas loads local .glb / .gltf files only — never starts Blender or ComfyUI.");

  anim_timer_.setInterval(16);
  connect(&anim_timer_, &QTimer::timeout, this, &BuildingViewerController::on_anim_tick);
}

void BuildingViewerController::load_local_model(const std::filesystem::path& file_path,
                                                const QString& expected_hint, bool force_reload) {
  placeholder_hint_ = expected_hint;
  std::string verr;
  if (!validate_local_gltf_path(file_path, {}, &verr)) {
    set_empty_placeholder(QStringLiteral("Unable to load local 3D model"), expected_hint,
                          QString::fromStdString(verr));
    return;
  }

  const QUrl next_url = QUrl::fromLocalFile(QString::fromStdString(file_path.string()));
  flying_ = false;
  set_auto_rotate(false);
  const bool same_source = model_source_url_ == next_url;
  // RuntimeLoader does not signal a new load when its URL stays the same.
  if (same_source && !force_reload && model_error_.isEmpty()) {
    resetCamera();
    return;
  }
  has_model_ = true;
  model_loaded_ = false;
  model_error_.clear();
  if (same_source) {
    model_source_url_ = QUrl();
    emit source_changed();
  }
  model_source_url_ = next_url;
  emit source_changed();
  emit model_changed();
}

void BuildingViewerController::set_empty_placeholder(const QString& headline,
                                                     const QString& expected_hint,
                                                     const QString& status_note) {
  flying_ = false;
  set_auto_rotate(false);
  has_model_ = false;
  model_loaded_ = false;
  model_error_.clear();
  model_source_url_ = QUrl();
  placeholder_headline_ = headline;
  placeholder_hint_ = expected_hint;
  placeholder_status_ = status_note;
  camera_.frame_bounds({-3.0, 0.0, -3.0}, {3.0, 4.0, 3.0});
  plinth_radius_ = 5.5f;
  plinth_y_ = -0.02f;
  set_active_view_preset_int(static_cast<int>(CameraViewPreset::Iso));
  emit source_changed();
  emit model_changed();
  emit camera_changed();
}

void BuildingViewerController::set_lighting_preset(LightingPreset preset) {
  if (preset_ == preset) return;
  preset_ = preset;
  emit shading_changed();
}

void BuildingViewerController::set_camera_view_preset(CameraViewPreset preset) {
  TurntableCamera3D dest = camera_;
  dest.apply_view_preset(preset);
  set_active_view_preset_int(static_cast<int>(preset));
  start_fly_to(dest);
}

void BuildingViewerController::set_wireframe_enabled(bool enabled) {
  if (wireframe_enabled_ == enabled) return;
  wireframe_enabled_ = enabled;
  emit shading_changed();
}

void BuildingViewerController::set_reduced_motion(bool reduced) {
  if (reduced_motion_ == reduced) return;
  reduced_motion_ = reduced;
  if (reduced_motion_) {
    auto_rotate_ = false;
    if (flying_) {
      flying_ = false;
      camera_ = fly_to_;
      emit camera_changed();
    }
    anim_timer_.stop();
  }
  emit motion_changed();
}

void BuildingViewerController::set_auto_rotate(bool enabled) {
  const bool next = enabled && !reduced_motion_ && has_model_ && model_error_.isEmpty();
  if (auto_rotate_ == next) return;
  auto_rotate_ = next;
  if (auto_rotate_) {
    spin_clock_.start();
    frame_clock_.start();
  }
  if (auto_rotate_ && !anim_timer_.isActive()) {
    anim_timer_.start();
  } else if (!auto_rotate_ && !flying_) {
    anim_timer_.stop();
  }
  emit motion_changed();
}

QVector3D BuildingViewerController::cam_pos() const {
  const Vec3 e = camera_.eye_position();
  return QVector3D(static_cast<float>(e.x), static_cast<float>(e.y), static_cast<float>(e.z));
}

void BuildingViewerController::orbitBy(double delta_yaw_deg, double delta_pitch_deg) {
  flying_ = false;
  set_auto_rotate(false);
  camera_.orbit_by(delta_yaw_deg, delta_pitch_deg);
  set_active_view_preset_int(-1);
  emit camera_changed();
}

void BuildingViewerController::panBy(double dx_pixels, double dy_pixels, double viewport_height) {
  if (flying_) set_active_view_preset_int(-1);
  flying_ = false;
  set_auto_rotate(false);
  camera_.pan_by(dx_pixels, dy_pixels, viewport_height);
  emit camera_changed();
}

void BuildingViewerController::zoomBy(double scale_factor) {
  if (flying_) set_active_view_preset_int(-1);
  flying_ = false;
  set_auto_rotate(false);
  camera_.zoom_by(scale_factor);
  emit camera_changed();
}

void BuildingViewerController::resetCamera() {
  TurntableCamera3D dest = camera_;
  dest.reset();
  set_active_view_preset_int(static_cast<int>(CameraViewPreset::Iso));
  start_fly_to(dest);
}

void BuildingViewerController::prime_bounds(const Vec3& bmin, const Vec3& bmax) {
  const double span = std::hypot(bmax.x - bmin.x, bmax.z - bmin.z);
  if (!(span > 0.001) || !std::isfinite(span)) return;
  flying_ = false;
  camera_.frame_bounds(bmin, bmax);
  plinth_radius_ = static_cast<float>(std::max(1.5, span * 0.68));
  plinth_y_ = static_cast<float>(bmin.y - 0.02);
  set_active_view_preset_int(static_cast<int>(CameraViewPreset::Iso));
  emit model_changed();
  emit camera_changed();
}

void BuildingViewerController::onModelReady(const QVector3D& bounds_min,
                                            const QVector3D& bounds_max) {
  if (model_source_url_.isEmpty()) return;
  model_loaded_ = true;
  model_error_.clear();

  const Vec3 bmin{bounds_min.x(), bounds_min.y(), bounds_min.z()};
  const Vec3 bmax{bounds_max.x(), bounds_max.y(), bounds_max.z()};
  const double span = std::hypot(bmax.x - bmin.x, bmax.z - bmin.z);
  if (span > 0.001 && std::isfinite(span)) {
    flying_ = false;
    camera_.frame_bounds(bmin, bmax);
    plinth_radius_ = static_cast<float>(std::max(1.5, span * 0.68));
    plinth_y_ = static_cast<float>(bmin.y - 0.02);
    set_active_view_preset_int(static_cast<int>(CameraViewPreset::Iso));
  }
  emit model_changed();
  emit camera_changed();
  emit load_finished(true, {});
}

void BuildingViewerController::onModelError(const QString& err) {
  if (model_source_url_.isEmpty()) return;
  flying_ = false;
  set_auto_rotate(false);
  model_loaded_ = false;
  model_error_ = err.isEmpty() ? QStringLiteral("Failed to load glTF model") : err;
  placeholder_headline_ = QStringLiteral("Could not render 3D model");
  placeholder_status_ = model_error_;
  emit model_changed();
  emit load_finished(false, model_error_);
}

void BuildingViewerController::start_fly_to(const TurntableCamera3D& destination) {
  if (reduced_motion_) {
    flying_ = false;
    camera_ = destination;
    emit camera_changed();
    return;
  }
  fly_from_ = camera_;
  fly_to_ = destination;
  flying_ = true;
  fly_clock_.restart();
  if (!anim_timer_.isActive()) anim_timer_.start();
}

void BuildingViewerController::on_anim_tick() {
  bool dirty = false;
  if (flying_) {
    const double t = static_cast<double>(fly_clock_.elapsed()) / kFlyDurationMs;
    camera_ = lerp_turntable(fly_from_, fly_to_, t, reduced_motion_);
    if (t >= 1.0) {
      flying_ = false;
      // Hand back to the turntable without a speed jump.
      if (auto_rotate_) {
        spin_clock_.start();
        frame_clock_.start();
      }
    }
    dirty = true;
  } else if (auto_rotate_ && !reduced_motion_) {
    // Frame-rate independent turntable with a short ease-in (no jump when switched on).
    if (!frame_clock_.isValid()) frame_clock_.start();
    if (!spin_clock_.isValid()) spin_clock_.start();
    const double dt_ms = std::clamp(static_cast<double>(frame_clock_.restart()), 0.0, 50.0);
    const double ramp = std::clamp(static_cast<double>(spin_clock_.elapsed()) / kTurntableEaseInMs, 0.0, 1.0);
    const double ease = ramp * ramp * (3.0 - 2.0 * ramp);  // smoothstep
    camera_.orbit_by(kTurntableDegPerSec * (dt_ms / 1000.0) * ease, 0.0);
    set_active_view_preset_int(-1);
    dirty = true;
  }

  if (dirty) emit camera_changed();
  if (!flying_ && !auto_rotate_) anim_timer_.stop();
}

void BuildingViewerController::set_active_view_preset_int(int next) {
  if (active_view_preset_ == next) return;
  active_view_preset_ = next;
  emit view_preset_changed();
}

}  // namespace rp::dashboard::atlas_buildings
