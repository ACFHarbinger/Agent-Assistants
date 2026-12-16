// Orbit camera math, camera presets and preset framing for the 3D graph.
#include "screens/atlas/graph3d/atlas_graph_3d_model.hpp"

#include <algorithm>
#include <cmath>

#include "screens/atlas/graph3d/atlas_graph_3d_model_detail.hpp"

namespace rp::dashboard::atlas_graph_3d {

namespace {

using namespace detail_graph_3d_model;

double wrap_angle_deg(double a) {
  while (a > 180.0) a -= 360.0;
  while (a <= -180.0) a += 360.0;
  return a;
}

// Distance that puts the outer ring, plus a little padding, inside a 44° vertical FOV.
// A portrait viewport is limited by the horizontal field, so the camera steps back.
double framing_distance(const Graph3DLayout& layout, double viewport_aspect) {
  const double aspect =
      (std::isfinite(viewport_aspect) && viewport_aspect > 0.05) ? viewport_aspect : (16.0 / 9.0);
  const double outer = std::max(layout.outer_ring_radius, 80.0);
  const double y_span = std::max(layout.outer_ring_y - layout.floor_y, 40.0);
  const double radius = std::hypot(outer + 46.0, y_span * 0.5 + 34.0);
  constexpr double kFovDeg = 44.0;
  const double tan_v = std::tan(kFovDeg * 0.5 * kDegToRad);
  const double tan_lim = std::min(tan_v, tan_v * aspect);
  const double dist = (radius * 1.16) / std::max(tan_lim, 0.05);
  return std::clamp(dist, OrbitCamera3D::kMinDistance, OrbitCamera3D::kMaxDistance);
}

}  // namespace

void OrbitCamera3D::reset() {
  yaw_deg = -24.0;
  pitch_deg = 26.0;
  distance = 860.0;
  target = {0.0, 12.0, 0.0};
}

void OrbitCamera3D::orbit_by(double delta_yaw_deg, double delta_pitch_deg) {
  yaw_deg = wrap_angle_deg(yaw_deg + delta_yaw_deg);
  pitch_deg = std::clamp(pitch_deg + delta_pitch_deg, kMinPitchDeg, kMaxPitchDeg);
}

void OrbitCamera3D::zoom_by(double scale_factor) {
  if (!std::isfinite(scale_factor) || scale_factor <= 0.0) return;
  distance = std::clamp(distance * scale_factor, kMinDistance, kMaxDistance);
}

void OrbitCamera3D::pan_by(double dx_pixels, double dy_pixels, double viewport_height) {
  const double h = std::max(viewport_height, 100.0);
  // Pan speed scales linearly with camera distance so dragging feels 1:1 at any zoom.
  const double world_per_px = (distance * 0.85) / h;
  const double yaw = yaw_deg * kDegToRad;
  const double pitch = pitch_deg * kDegToRad;

  // Camera right vector in XZ plane:
  const double rx = std::cos(yaw);
  const double rz = -std::sin(yaw);

  // Camera up vector:
  const double ux = -std::sin(yaw) * std::sin(pitch);
  const double uy = std::cos(pitch);
  const double uz = -std::cos(yaw) * std::sin(pitch);

  target.x += (-dx_pixels * rx + dy_pixels * ux) * world_per_px;
  target.y += (dy_pixels * uy) * world_per_px;
  target.z += (-dx_pixels * rz + dy_pixels * uz) * world_per_px;

  // Keep pan target within reasonable graph bounds so user cannot get completely lost.
  target.x = std::clamp(target.x, -700.0, 700.0);
  target.y = std::clamp(target.y, -350.0, 450.0);
  target.z = std::clamp(target.z, -700.0, 700.0);
}

void OrbitCamera3D::focus_on(const Vec3& world_pos, double focus_distance) {
  target = world_pos;
  distance = std::clamp(focus_distance, kMinDistance, kMaxDistance);
}

Vec3 OrbitCamera3D::eye_position() const {
  const double yaw = yaw_deg * kDegToRad;
  const double pitch = pitch_deg * kDegToRad;
  const double cos_p = std::cos(pitch);
  return {
      target.x + distance * cos_p * std::sin(yaw),
      target.y + distance * std::sin(pitch),
      target.z + distance * cos_p * std::cos(yaw),
  };
}

OrbitCamera3D lerp_camera(const OrbitCamera3D& from, const OrbitCamera3D& to, double t,
                          bool reduced_motion) {
  if (reduced_motion || t >= 1.0) return to;
  if (t <= 0.0) return from;
  // OutCubic easing: 1 - (1 - t)^3
  const double inv = 1.0 - std::clamp(t, 0.0, 1.0);
  const double e = 1.0 - inv * inv * inv;

  OrbitCamera3D out;
  // Shortest-path angular lerp for yaw.
  const double dyaw = wrap_angle_deg(to.yaw_deg - from.yaw_deg);
  out.yaw_deg = wrap_angle_deg(from.yaw_deg + dyaw * e);
  out.pitch_deg = from.pitch_deg + (to.pitch_deg - from.pitch_deg) * e;
  out.distance = from.distance + (to.distance - from.distance) * e;
  out.target.x = from.target.x + (to.target.x - from.target.x) * e;
  out.target.y = from.target.y + (to.target.y - from.target.y) * e;
  out.target.z = from.target.z + (to.target.z - from.target.z) * e;
  return out;
}

std::string camera_preset_label(CameraPreset preset) {
  switch (preset) {
    case CameraPreset::Reset:
      return "Reset";
    case CameraPreset::Fit:
      return "Fit";
    case CameraPreset::Front:
      return "Front";
    case CameraPreset::ThreeQuarter:
      return "Three-quarter";
    case CameraPreset::Top:
      return "Top";
  }
  return "Reset";
}

OrbitCamera3D camera_for_preset(CameraPreset preset, const Graph3DLayout& layout,
                                double viewport_aspect) {
  OrbitCamera3D cam;
  cam.reset();
  if (preset == CameraPreset::Reset) return cam;

  cam.target = {0.0, 12.0, 0.0};
  cam.distance = framing_distance(layout, viewport_aspect);
  switch (preset) {
    case CameraPreset::Fit:
      cam.yaw_deg = -18.0;
      cam.pitch_deg = 30.0;
      break;
    case CameraPreset::Front:
      cam.yaw_deg = 0.0;
      cam.pitch_deg = 8.0;
      break;
    case CameraPreset::ThreeQuarter:
      cam.yaw_deg = -48.0;
      cam.pitch_deg = 34.0;
      break;
    case CameraPreset::Top:
      cam.yaw_deg = -16.0;
      cam.pitch_deg = 72.0;
      break;
    case CameraPreset::Reset:
      break;
  }
  return cam;
}

}  // namespace rp::dashboard::atlas_graph_3d
