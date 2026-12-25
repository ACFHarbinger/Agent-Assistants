#include "screens/figure_lab/view3d/figure_view3d.hpp"

#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QResizeEvent>
#include <QTimer>

#include "screens/figure_lab/core/honest.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace rp::dashboard::figure_lab {

namespace {
constexpr int kThrottleMs = 30;      // coalesce slider ticks into one redraw per frame
constexpr int kTurntableMs = 50;     // turntable step period
constexpr double kTurntableStep = 1.0;  // degrees per step: 20 degrees a second
}  // namespace

FigureView3D::FigureView3D(QWidget* parent) : QWidget(parent) {
  setObjectName(QStringLiteral("figureView3D"));
  setAttribute(Qt::WA_OpaquePaintEvent);
  throttle_ = new QTimer(this);
  throttle_->setSingleShot(true);
  throttle_->setInterval(kThrottleMs);
  connect(throttle_, &QTimer::timeout, this, [this] { applyPending(); });
  turntable_timer_ = new QTimer(this);
  turntable_timer_->setInterval(kTurntableMs);
  connect(turntable_timer_, &QTimer::timeout, this, [this] {
    yaw_deg_ = std::fmod(yaw_deg_ + kTurntableStep, 360.0);
    scheduleUpdate(false);
  });
}

FigureView3D::~FigureView3D() = default;

bool FigureView3D::loadGlb(const QString& path) {
  FigureMesh mesh;
  std::string err;
  if (!load_figure_glb(path.toStdString(), mesh, &err)) {
    error_ = QString::fromStdString(err);
    return false;
  }
  original_ = std::move(mesh);
  label_ = path.section(QLatin1Char('/'), -1);
  afterModelChanged();
  return true;
}

bool FigureView3D::setGlbBytes(const QByteArray& bytes, const QString& label) {
  std::vector<std::uint8_t> data(reinterpret_cast<const std::uint8_t*>(bytes.constData()),
                                 reinterpret_cast<const std::uint8_t*>(bytes.constData()) + bytes.size());
  FigureMesh mesh;
  std::string err;
  if (!parse_figure_glb(data, mesh, &err)) {
    error_ = QString::fromStdString(err);
    return false;
  }
  original_ = std::move(mesh);
  label_ = label;
  afterModelChanged();
  return true;
}

void FigureView3D::clearModel() {
  original_ = FigureMesh{};
  label_.clear();
  afterModelChanged();
}

void FigureView3D::afterModelChanged() {
  error_.clear();
  adjusted_ = FigureMesh{};
  adjusted_valid_ = false;
  ghost_mask_.clear();
  ghost_valid_ = false;
  frozen_scale_.reset();
  if (editing_ && hasModel()) frozen_scale_ = choose_scale(original_.height, targets_);
  emit modelChanged();
  scheduleUpdate(true);
  flush();
}

void FigureView3D::setTargets(const CardTargets& targets) {
  targets_ = targets;
  readings_pending_ = true;
  scheduleUpdate(false);
}

void FigureView3D::setProfile(const FigureProfile& profile) {
  profile_ = profile;
  scheduleUpdate(true);
}

void FigureView3D::setPlacedBands(bool bust, bool waist, bool hips) {
  placed_ = {bust, waist, hips};
  readings_pending_ = true;
  scheduleUpdate(false);
}

void FigureView3D::setView(FigureView view) {
  view_ = view;
  if (!turntable_) yaw_deg_ = view_yaw_degrees(view);
  scheduleUpdate(false);
}

void FigureView3D::setGhost(bool on, double opacity) {
  ghost_ = on;
  ghost_opacity_ = std::clamp(opacity, 0.0, 1.0);
  scheduleUpdate(false);
}

void FigureView3D::setOverlay(bool on) {
  overlay_ = on;
  scheduleUpdate(false);
}

void FigureView3D::setMirrorOverlay(bool on) {
  mirror_ = on;
  scheduleUpdate(false);
}

void FigureView3D::setBandFraction(Band band, double at) {
  if (at <= 0.05 || at >= 0.95) return;
  profile_.band_at[static_cast<std::size_t>(band)] = at;
  placed_[static_cast<std::size_t>(band)] = true;
  readings_pending_ = true;
  scheduleUpdate(false);
}

void FigureView3D::setCameraDistance(double distance) {
  camera_distance_ = distance > 0 ? distance : 0;
  ghost_valid_ = false;
  scheduleUpdate(false);
}

void FigureView3D::setLightPreset(LightPreset light) {
  light_ = light;
  scheduleUpdate(false);
}

void FigureView3D::setYawDegrees(double yaw_deg) {
  yaw_deg_ = yaw_deg;
  ghost_valid_ = false;
  scheduleUpdate(false);
}

void FigureView3D::setWire(bool on) {
  wire_ = on;
  scheduleUpdate(false);
}

bool FigureView3D::cameraLocked() const {
  if (!hasModel() || turntable_ || camera_distance_ > 0) return false;
  return camera_on_preset(yaw_deg_, view_yaw_degrees(view_));
}

void FigureView3D::setTurntable(bool on) {
  turntable_ = on;
  if (on) {
    turntable_timer_->start();
  } else {
    turntable_timer_->stop();
    yaw_deg_ = view_yaw_degrees(view_);
    scheduleUpdate(false);
  }
}

void FigureView3D::setEditing(bool editing) {
  if (editing == editing_) return;
  editing_ = editing;
  if (editing && hasModel()) {
    frozen_scale_ = choose_scale(original_.height, targets_);
  } else {
    frozen_scale_.reset();
  }
  readings_pending_ = true;
  scheduleUpdate(false);
}

void FigureView3D::scheduleUpdate(bool profile_changed) {
  if (profile_changed) profile_pending_ = true;
  if (!throttle_->isActive()) throttle_->start();
}

void FigureView3D::flush() {
  throttle_->stop();
  applyPending();
}

const FigureMesh& FigureView3D::shownMesh() const { return adjusted_valid_ ? adjusted_ : original_; }

void FigureView3D::recomputeReadings() {
  FigureReadings r;
  if (hasModel()) {
    r.scale = (editing_ && frozen_scale_) ? *frozen_scale_ : choose_scale(original_.height, targets_);
    r.truncated = original_.truncated;
    r.triangles = original_.triangle_count();
    r.original = measure_bands(original_, profile_, r.scale, targets_, placed_, original_.height);
    r.adjusted = adjusted_valid_ ? measure_bands(adjusted_, profile_, r.scale, targets_, placed_, original_.height)
                                 : r.original;
  }
  readings_ = std::move(r);
}

void FigureView3D::applyPending() {
  bool readings_changed = false;
  if (profile_pending_) {
    profile_pending_ = false;
    adjusted_valid_ = hasModel() && !profile_.is_identity();
    adjusted_ = adjusted_valid_ ? apply_profile(original_, profile_) : FigureMesh{};
    readings_pending_ = true;
  }
  if (readings_pending_) {
    readings_pending_ = false;
    recomputeReadings();
    readings_changed = true;
  }
  if (width() > 0 && height() > 0) image_ = compose(size(), yaw_deg_, view_);
  update();
  if (readings_changed) emit measurementsChanged();
}

QImage FigureView3D::renderImage(const QSize& size) { return renderImage(size, view_); }

QImage FigureView3D::renderImage(const QSize& size, FigureView view) {
  flush();
  const double yaw = (view == view_ && turntable_) ? yaw_deg_ : view_yaw_degrees(view);
  return compose(size, yaw, view);
}

std::optional<double> FigureView3D::millimetresPerPixel() const {
  return mm_per_pixel(readings_.scale, last_px_per_unit_);
}

const std::vector<std::uint8_t>& FigureView3D::ghostMask(const RasterFrame& frame) {
  const RasterFrame& g = ghost_frame_;
  const bool same = ghost_valid_ && g.width == frame.width && g.height == frame.height &&
                    g.yaw_deg == frame.yaw_deg && g.px_per_unit == frame.px_per_unit &&
                    g.floor_x == frame.floor_x && g.floor_y == frame.floor_y &&
                    g.camera_distance == frame.camera_distance;
  if (!same) {
    ghost_mask_ = render_silhouette(original_, frame);
    ghost_frame_ = frame;
    ghost_valid_ = true;
  }
  return ghost_mask_;
}

void FigureView3D::paintEvent(QPaintEvent* /*event*/) {
  QPainter p(this);
  if (image_.size() != size()) {
    // A resize is pending; show what we have, scaled, until the throttled redraw lands.
    p.fillRect(rect(), QColor(0x1b, 0x1d, 0x22));
    if (!image_.isNull()) p.drawImage(rect(), image_);
    return;
  }
  p.drawImage(0, 0, image_);
}

void FigureView3D::resizeEvent(QResizeEvent* event) {
  QWidget::resizeEvent(event);
  scheduleUpdate(false);
}

void FigureView3D::mousePressEvent(QMouseEvent* event) {
  if (!hasModel() || !cameraLocked()) return;
  const FigureReadings& r = readings_;
  int best = -1;
  double best_d = 12.0;
  for (Band b : kBands) {
    const double y = height() * (1.0 - r.original[static_cast<std::size_t>(b)].at) * 0.85 + height() * 0.08;
    const double d = std::abs(event->position().y() - y);
    if (d < best_d) {
      best_d = d;
      best = static_cast<int>(b);
    }
  }
  drag_band_ = best;
}

void FigureView3D::mouseMoveEvent(QMouseEvent* event) {
  if (drag_band_ < 0 || !hasModel()) return;
  const double at = 1.0 - (event->position().y() / std::max(1, height()));
  setBandFraction(static_cast<Band>(drag_band_), std::clamp(at, 0.08, 0.92));
}

void FigureView3D::mouseReleaseEvent(QMouseEvent*) { drag_band_ = -1; }

}  // namespace rp::dashboard::figure_lab
