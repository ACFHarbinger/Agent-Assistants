// SceneCamera (orbit / walk, projection) and compass heading helpers.
#include "scene_nav_model.hpp"

#include <algorithm>
#include <cmath>

#include "scene_nav_model_detail.hpp"

namespace rp::dashboard::atlas_scene {

namespace {

using namespace detail_nav;

constexpr double kPi = 3.14159265358979323846;
constexpr double kDegToRad = kPi / 180.0;

Vec3 vec_sub(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 vec_add(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 vec_scale(const Vec3& a, double s) { return {a.x * s, a.y * s, a.z * s}; }
double vec_dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

Vec3 vec_cross(const Vec3& a, const Vec3& b) {
  return {
      a.y * b.z - a.z * b.y,
      a.z * b.x - a.x * b.z,
      a.x * b.y - a.y * b.x,
  };
}

Vec3 vec_norm(const Vec3& v) {
  const double len = std::sqrt(vec_dot(v, v));
  if (len < 1e-9) return {0.0, 0.0, -1.0};
  return vec_scale(v, 1.0 / len);
}

}  // namespace

// ---------------------------------------------------------------------------
// SceneCamera
// ---------------------------------------------------------------------------
void SceneCamera::reset() {
  mode = CameraMode::Orbit;
  target = {0.0, 0.0, 0.0};
  walk_pos = {0.0, eye_height, 14.0};
  yaw_deg = 32.0;
  pitch_deg = 24.0;
  distance = 22.0;
}

void SceneCamera::set_mode(CameraMode next_mode) {
  if (mode == next_mode) return;
  if (next_mode == CameraMode::Walk) {
    const Vec3 eye = eye_position();
    walk_pos = {eye.x, eye_height, eye.z};
    // Look toward the former orbit target along a level/slight pitch.
    pitch_deg = clamp_d(-pitch_deg * 0.4, -75.0, 75.0);
  } else {
    // Place orbit target 14m ahead of the walk position on the ground plane.
    const Vec3 fwd = forward_vector();
    target = {walk_pos.x + fwd.x * 14.0, 0.0, walk_pos.z + fwd.z * 14.0};
    distance = 16.0;
    pitch_deg = clamp_d(std::max(18.0, -pitch_deg), 5.0, 82.0);
  }
  mode = next_mode;
}

void SceneCamera::toggle_mode() {
  set_mode(mode == CameraMode::Orbit ? CameraMode::Walk : CameraMode::Orbit);
}

void SceneCamera::orbit_or_look(double delta_yaw_deg, double delta_pitch_deg) {
  yaw_deg = std::fmod(yaw_deg + delta_yaw_deg, 360.0);
  if (yaw_deg < -180.0) yaw_deg += 360.0;
  if (yaw_deg > 180.0) yaw_deg -= 360.0;
  if (mode == CameraMode::Orbit) {
    pitch_deg = clamp_d(pitch_deg + delta_pitch_deg, 5.0, 82.0);
  } else {
    pitch_deg = clamp_d(pitch_deg + delta_pitch_deg, -75.0, 75.0);
  }
}

void SceneCamera::dolly(double factor) {
  if (!std::isfinite(factor) || factor <= 0.0) return;
  if (mode == CameraMode::Orbit) {
    distance = clamp_d(distance * factor, 3.0, 120.0);
  } else {
    // In Walk mode, dolly steps forward/backward along horizontal facing.
    move_walk((1.0 - factor) * 6.0, 0.0, 0.0);
  }
}

void SceneCamera::pan_ground(double right_meters, double forward_meters) {
  const double yaw_rad = yaw_deg * kDegToRad;
  const Vec3 fwd_xz{std::sin(yaw_rad), 0.0, -std::cos(yaw_rad)};
  const Vec3 right_xz{std::cos(yaw_rad), 0.0, std::sin(yaw_rad)};
  const Vec3 delta = vec_add(vec_scale(right_xz, right_meters), vec_scale(fwd_xz, forward_meters));
  if (mode == CameraMode::Orbit) {
    target = vec_add(target, delta);
  } else {
    walk_pos = vec_add(walk_pos, delta);
  }
}

void SceneCamera::move_walk(double forward_meters, double right_meters, double up_meters) {
  const double yaw_rad = yaw_deg * kDegToRad;
  const Vec3 fwd_xz{std::sin(yaw_rad), 0.0, -std::cos(yaw_rad)};
  const Vec3 right_xz{std::cos(yaw_rad), 0.0, std::sin(yaw_rad)};
  const Vec3 delta = vec_add(vec_scale(fwd_xz, forward_meters), vec_scale(right_xz, right_meters));
  if (mode == CameraMode::Walk) {
    walk_pos.x += delta.x;
    walk_pos.y = clamp_d(walk_pos.y + up_meters, 0.5, 40.0);
    walk_pos.z += delta.z;
  } else {
    target.x += delta.x;
    target.z += delta.z;
  }
}

Vec3 SceneCamera::eye_position() const {
  if (mode == CameraMode::Walk) {
    return walk_pos;
  }
  const double yaw_rad = yaw_deg * kDegToRad;
  const double pitch_rad = pitch_deg * kDegToRad;
  const double horiz = distance * std::cos(pitch_rad);
  // Looking along (+sin(yaw), -sin(pitch), -cos(yaw)), so eye sits opposite.
  return {
      target.x - std::sin(yaw_rad) * horiz,
      target.y + distance * std::sin(pitch_rad),
      target.z + std::cos(yaw_rad) * horiz,
  };
}

Vec3 SceneCamera::forward_vector() const {
  if (mode == CameraMode::Orbit) {
    return vec_norm(vec_sub(target, eye_position()));
  }
  const double yaw_rad = yaw_deg * kDegToRad;
  const double pitch_rad = pitch_deg * kDegToRad;
  return vec_norm({
      std::sin(yaw_rad) * std::cos(pitch_rad),
      std::sin(pitch_rad),
      -std::cos(yaw_rad) * std::cos(pitch_rad),
  });
}

Vec3 SceneCamera::right_vector() const {
  return vec_norm(vec_cross(forward_vector(), {0.0, 1.0, 0.0}));
}

Vec3 SceneCamera::up_vector() const {
  return vec_norm(vec_cross(right_vector(), forward_vector()));
}

ProjectedPoint SceneCamera::project(const Vec3& world_pt, double viewport_w,
                                    double viewport_h) const {
  ProjectedPoint out;
  if (viewport_w <= 1.0 || viewport_h <= 1.0) return out;
  const Vec3 eye = eye_position();
  const Vec3 fwd = forward_vector();
  const Vec3 right = right_vector();
  const Vec3 up = up_vector();
  const Vec3 rel = vec_sub(world_pt, eye);
  const double z = vec_dot(rel, fwd);
  out.depth = z;
  if (z <= near_plane) return out;
  const double x = vec_dot(rel, right);
  const double y = vec_dot(rel, up);
  const double focal = (viewport_h * 0.5) / std::tan((fov_y_deg * 0.5) * kDegToRad);
  out.x = viewport_w * 0.5 + (x / z) * focal;
  out.y = viewport_h * 0.5 - (y / z) * focal;
  out.visible = true;
  return out;
}

bool SceneCamera::project_segment(const Vec3& a, const Vec3& b, double viewport_w,
                                  double viewport_h, ProjectedPoint& out_a,
                                  ProjectedPoint& out_b) const {
  if (viewport_w <= 1.0 || viewport_h <= 1.0) return false;
  const Vec3 eye = eye_position();
  const Vec3 fwd = forward_vector();
  const double za = vec_dot(vec_sub(a, eye), fwd);
  const double zb = vec_dot(vec_sub(b, eye), fwd);
  if (za <= near_plane && zb <= near_plane) return false;
  Vec3 pa = a;
  Vec3 pb = b;
  if (za <= near_plane) {
    const double t = (near_plane + 1e-4 - za) / (zb - za);
    pa = {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
  } else if (zb <= near_plane) {
    const double t = (near_plane + 1e-4 - zb) / (za - zb);
    pb = {b.x + (a.x - b.x) * t, b.y + (a.y - b.y) * t, b.z + (a.z - b.z) * t};
  }
  out_a = project(pa, viewport_w, viewport_h);
  out_b = project(pb, viewport_w, viewport_h);
  return out_a.visible && out_b.visible;
}

double normalize_heading_deg(double yaw_deg) {
  if (!std::isfinite(yaw_deg)) return 0.0;
  double norm = std::fmod(yaw_deg, 360.0);
  if (norm < 0.0) norm += 360.0;
  if (norm >= 360.0 || std::fabs(norm) < 1e-12) norm = 0.0;
  return norm;
}

std::string compass_cardinal(double yaw_deg) {
  static constexpr const char* kPoints[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  const double norm = normalize_heading_deg(yaw_deg);
  const int sector = static_cast<int>(std::floor((norm + 22.5) / 45.0)) % 8;
  return kPoints[sector];
}

std::string format_compass_heading(double yaw_deg) {
  const double norm = normalize_heading_deg(yaw_deg);
  const int deg = static_cast<int>(std::lround(norm)) % 360;
  return compass_cardinal(static_cast<double>(deg)) + " · " + std::to_string(deg) + "°";
}

}  // namespace rp::dashboard::atlas_scene
