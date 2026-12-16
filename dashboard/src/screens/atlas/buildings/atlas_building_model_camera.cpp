// Turntable camera math for the building viewer.
#include "screens/atlas/buildings/atlas_building_model.hpp"

#include <algorithm>
#include <cmath>

#include "screens/atlas/buildings/atlas_building_model_detail.hpp"

namespace rp::dashboard::atlas_buildings {

namespace {

using namespace detail_building_model;

double wrap_angle_deg(double a) {
  while (a > 180.0) a -= 360.0;
  while (a <= -180.0) a += 360.0;
  return a;
}

}  // namespace

void TurntableCamera3D::frame_bounds(const Vec3& bounds_min, const Vec3& bounds_max) {
  const double dx = std::max(0.01, bounds_max.x - bounds_min.x);
  const double dy = std::max(0.01, bounds_max.y - bounds_min.y);
  const double dz = std::max(0.01, bounds_max.z - bounds_min.z);
  default_target = {
      0.5 * (bounds_min.x + bounds_max.x),
      bounds_min.y + dy * 0.50,
      0.5 * (bounds_min.z + bounds_max.z),
  };
  model_radius = std::max(0.5, 0.5 * std::sqrt(dx * dx + dy * dy + dz * dz));
  // 42 deg vertical FOV -> ensure tall spires & full plinth both sit comfortably inside frame.
  default_distance = std::max({3.0, model_radius * 3.45, dy * 2.45});
  default_yaw_deg = 32.0;
  default_pitch_deg = 22.0;
  reset();
}

void TurntableCamera3D::reset() {
  yaw_deg = default_yaw_deg;
  pitch_deg = default_pitch_deg;
  distance = default_distance;
  target = default_target;
}

void TurntableCamera3D::apply_view_preset(CameraViewPreset preset) {
  if (preset == CameraViewPreset::Iso) {
    yaw_deg = default_yaw_deg;
    pitch_deg = default_pitch_deg;
    return;
  }
  const CameraAngles angles = camera_view_preset_angles(preset);
  yaw_deg = wrap_angle_deg(angles.yaw_deg);
  pitch_deg = std::clamp(angles.pitch_deg, kMinPitchDeg, kMaxPitchDeg);
}

void TurntableCamera3D::orbit_by(double delta_yaw_deg, double delta_pitch_deg) {
  yaw_deg = wrap_angle_deg(yaw_deg + delta_yaw_deg);
  pitch_deg = std::clamp(pitch_deg + delta_pitch_deg, kMinPitchDeg, kMaxPitchDeg);
}

void TurntableCamera3D::zoom_by(double scale_factor) {
  if (!std::isfinite(scale_factor) || scale_factor <= 0.0) return;
  const double min_d = std::max(0.5, default_distance * 0.25);
  const double max_d = std::max(min_d * 4.0, default_distance * 4.5);
  distance = std::clamp(distance * scale_factor, min_d, max_d);
}

void TurntableCamera3D::pan_by(double dx_pixels, double dy_pixels, double viewport_height) {
  const double h = std::max(viewport_height, 100.0);
  const double world_per_px = (distance * 0.85) / h;
  const double yaw = yaw_deg * kDegToRad;
  const double pitch = pitch_deg * kDegToRad;

  const double rx = std::cos(yaw);
  const double rz = -std::sin(yaw);
  const double ux = -std::sin(yaw) * std::sin(pitch);
  const double uy = std::cos(pitch);
  const double uz = -std::cos(yaw) * std::sin(pitch);

  target.x += (-dx_pixels * rx + dy_pixels * ux) * world_per_px;
  target.y += (dy_pixels * uy) * world_per_px;
  target.z += (-dx_pixels * rz + dy_pixels * uz) * world_per_px;

  const double max_pan = std::max(10.0, model_radius * 3.0);
  target.x = std::clamp(target.x, default_target.x - max_pan, default_target.x + max_pan);
  target.y = std::clamp(target.y, default_target.y - max_pan, default_target.y + max_pan);
  target.z = std::clamp(target.z, default_target.z - max_pan, default_target.z + max_pan);
}

Vec3 TurntableCamera3D::eye_position() const {
  const double yaw = yaw_deg * kDegToRad;
  const double pitch = pitch_deg * kDegToRad;
  const double cos_p = std::cos(pitch);
  return {
      target.x + distance * cos_p * std::sin(yaw),
      target.y + distance * std::sin(pitch),
      target.z + distance * cos_p * std::cos(yaw),
  };
}

TurntableCamera3D lerp_turntable(const TurntableCamera3D& from, const TurntableCamera3D& to,
                                 double t, bool reduced_motion) {
  if (reduced_motion || t >= 1.0) return to;
  if (t <= 0.0) return from;
  const double inv = 1.0 - std::clamp(t, 0.0, 1.0);
  const double e = 1.0 - inv * inv * inv;  // OutCubic

  TurntableCamera3D out = to;
  const double dyaw = wrap_angle_deg(to.yaw_deg - from.yaw_deg);
  out.yaw_deg = wrap_angle_deg(from.yaw_deg + dyaw * e);
  out.pitch_deg = from.pitch_deg + (to.pitch_deg - from.pitch_deg) * e;
  out.distance = from.distance + (to.distance - from.distance) * e;
  out.target.x = from.target.x + (to.target.x - from.target.x) * e;
  out.target.y = from.target.y + (to.target.y - from.target.y) * e;
  out.target.z = from.target.z + (to.target.z - from.target.z) * e;
  return out;
}

}  // namespace rp::dashboard::atlas_buildings
