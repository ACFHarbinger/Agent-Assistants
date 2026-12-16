// Qt-free core of ca-topology: camera, projection, picking and labels.

#include "topology_core.hpp"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cmath>
#include <map>
#include <set>
#include <tuple>
#include "topology_core_detail.hpp"

namespace rp::dashboard::ca_topology {

using detail_topology_core::kPi;

namespace {

// ------------------------------------------------------------------ vector math

Vec3 sub(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
double dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 cross(const Vec3& a, const Vec3& b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
Vec3 normalize(const Vec3& v) {
  const double len = std::sqrt(dot(v, v));
  return len > 0.0 ? Vec3{v.x / len, v.y / len, v.z / len} : Vec3{};
}

// three.js Object3D.rotation.y applied to a point.
Vec3 rotate_y(const Vec3& p, double angle) {
  const double c = std::cos(angle);
  const double s = std::sin(angle);
  return {p.x * c + p.z * s, p.y, -p.x * s + p.z * c};
}

}  // namespace

// ==================================================================== camera

Camera default_camera() {
  Camera camera;
  camera.yaw = 0.0;
  camera.pitch = std::atan2(3.4, 6.8);
  camera.distance = std::hypot(3.4, 6.8);
  return camera;
}

Vec3 camera_position(const Camera& camera) {
  return {0.0, camera.distance * std::sin(camera.pitch), camera.distance * std::cos(camera.pitch)};
}

Camera orbit_step(Camera camera, double radians) {
  camera.yaw = std::remainder(camera.yaw + radians, 2.0 * kPi);
  return camera;
}

Camera drag_camera(Camera camera, double dx_px, double dy_px) {
  camera = orbit_step(camera, dx_px * kDragRadiansPerPixel);
  camera.pitch = std::clamp(camera.pitch + dy_px * kDragRadiansPerPixel, kMinPitch, kMaxPitch);
  return camera;
}

Camera zoom_camera(Camera camera, double wheel_steps) {
  const double far_limit = std::max(kMaxDistance, std::min(camera.distance, kMaxFitDistance));
  camera.distance = std::clamp(camera.distance * std::pow(0.9, wheel_steps), kMinDistance, far_limit);
  return camera;
}

Camera fit_camera(const Camera& camera, double width, double height, double fill) {
  Camera c = camera;
  c.shift_y = 0.0;
  if (width <= 0.0 || height <= 0.0) {
    c.distance = std::clamp(c.distance, kMinDistance, kMaxDistance);
    return c;
  }
  // Points that bound the scene at any yaw: the ring widened by an agent's radius, at a
  // sphere's top and bottom, plus the Hub's top and bottom.
  std::vector<Vec3> bounds;
  const double r = kRingRadius + kAgentRadius;
  for (int s = 0; s < 72; ++s) {
    const double t = 2.0 * kPi * s / 72.0;
    for (double y : {-kAgentRadius, kAgentRadius}) bounds.push_back({std::cos(t) * r, y, std::sin(t) * r});
  }
  bounds.push_back({0.0, kHubRadius, 0.0});
  bounds.push_back({0.0, -kHubRadius, 0.0});
  // At `distance`: whether the bounds fit once centred, and the shift that centres them.
  auto measure = [&](double distance, double* shift) {
    Camera probe = c;
    probe.yaw = 0.0;
    probe.distance = distance;
    double x0 = width, x1 = 0.0, y0 = height, y1 = 0.0;
    for (const Vec3& p : bounds) {
      const Projected q = project(probe, p, width, height);
      if (!q.visible) return false;
      x0 = std::min(x0, q.x);
      x1 = std::max(x1, q.x);
      y0 = std::min(y0, q.y);
      y1 = std::max(y1, q.y);
    }
    if (shift) *shift = (height / 2.0 - (y0 + y1) / 2.0) / height;
    const double mx = width * (1.0 - fill) / 2.0;
    return x0 >= mx && x1 <= width - mx && (y1 - y0) <= height * fill;
  };
  double lo = kMinDistance;
  double hi = kMaxDistance;
  // A tall, narrow canvas needs more than the zoom limit: widen the search to the far one.
  if (!measure(hi, nullptr)) hi = kMaxFitDistance;
  if (measure(lo, nullptr)) {
    hi = lo;
  } else if (measure(hi, nullptr)) {
    for (int i = 0; i < 40; ++i) {
      const double mid = (lo + hi) / 2.0;
      (measure(mid, nullptr) ? hi : lo) = mid;
    }
  }
  c.distance = hi;
  measure(hi, &c.shift_y);
  return c;
}

bool orbit_loop_allowed(bool orbit, bool visible, bool reduced_motion) {
  return orbit && visible && !reduced_motion;
}

Projected project(const Camera& camera, const Vec3& p, double width, double height) {
  Projected out;
  const Vec3 eye = camera_position(camera);
  const Vec3 forward = normalize(sub(Vec3{}, eye));
  const Vec3 right = normalize(cross(forward, Vec3{0.0, 1.0, 0.0}));
  const Vec3 up = cross(right, forward);
  const Vec3 v = sub(rotate_y(p, camera.yaw), eye);
  out.depth = dot(v, forward);
  out.visible = out.depth >= kNear && out.depth <= kFar && width > 0.0 && height > 0.0;
  if (out.depth <= 0.0 || height <= 0.0) return out;
  const double focal = (height / 2.0) / std::tan(camera.fov_degrees * kPi / 360.0);
  out.scale = focal / out.depth;
  out.x = width / 2.0 + dot(v, right) * out.scale;
  out.y = height / 2.0 - dot(v, up) * out.scale + camera.shift_y * height;
  return out;
}

Frame project_scene(const Scene& scene, const Camera& camera, double width, double height,
                    int ring_segments) {
  Frame frame;
  frame.width = width;
  frame.height = height;
  for (std::size_t i = 0; i < scene.nodes.size(); ++i) {
    const Projected c = project(camera, scene.nodes[i].position, width, height);
    if (!c.visible) continue;
    frame.nodes.push_back({i, c, scene.nodes[i].radius * c.scale});
  }
  for (std::size_t i = 0; i < scene.links.size(); ++i) {
    const Projected a = project(camera, scene.links[i].from, width, height);
    const Projected b = project(camera, scene.links[i].to, width, height);
    if (!a.visible || !b.visible) continue;
    frame.links.push_back({i, a, b});
  }
  if (!scene.nodes.empty() && ring_segments >= 3) {
    for (int s = 0; s <= ring_segments; ++s) {
      const double t = 2.0 * kPi * static_cast<double>(s) / static_cast<double>(ring_segments);
      frame.ring.push_back(project(camera, {std::cos(t) * kRingRadius, 0.0, std::sin(t) * kRingRadius},
                                   width, height));
    }
  }
  for (std::size_t i = 0; i < frame.links.size(); ++i) {
    frame.draw_order.push_back({DrawKind::kLink, i, (frame.links[i].from.depth + frame.links[i].to.depth) / 2.0});
  }
  for (std::size_t i = 0; i < frame.nodes.size(); ++i) {
    frame.draw_order.push_back({DrawKind::kNode, i, frame.nodes[i].center.depth});
  }
  // Far to near; at equal depth a link goes under a node.
  std::stable_sort(frame.draw_order.begin(), frame.draw_order.end(), [](const DrawItem& a, const DrawItem& b) {
    if (a.depth != b.depth) return a.depth > b.depth;
    return a.kind == DrawKind::kLink && b.kind == DrawKind::kNode;
  });
  return frame;
}

std::optional<Pick> pick_at(const Scene& scene, const Frame& frame, double x, double y) {
  std::optional<Pick> best;
  double best_depth = 0.0;
  auto offer = [&](DrawKind kind, const std::string& id, double depth) {
    if (!best || depth < best_depth) {
      best = Pick{kind, id};
      best_depth = depth;
    }
  };
  for (const FrameNode& n : frame.nodes) {
    const double d = std::hypot(x - n.center.x, y - n.center.y);
    if (d <= std::max(n.radius_px, 3.0)) {
      // Depth of the sphere's surface under the cursor, nearer than its centre.
      const double r = scene.nodes[n.index].radius;
      const double off = n.radius_px > 0.0 ? std::min(1.0, d / n.radius_px) : 0.0;
      offer(DrawKind::kNode, scene.nodes[n.index].id, n.center.depth - r * std::sqrt(1.0 - off * off));
    }
  }
  for (const FrameLink& l : frame.links) {
    const double dx = l.to.x - l.from.x;
    const double dy = l.to.y - l.from.y;
    const double len2 = dx * dx + dy * dy;
    double t = len2 > 0.0 ? ((x - l.from.x) * dx + (y - l.from.y) * dy) / len2 : 0.0;
    t = std::clamp(t, 0.0, 1.0);
    const double px = l.from.x + t * dx;
    const double py = l.from.y + t * dy;
    const double scale = l.from.scale + t * (l.to.scale - l.from.scale);
    if (std::hypot(x - px, y - py) <= std::max(kLinePickThreshold * scale, 2.0)) {
      offer(DrawKind::kLink, scene.links[l.index].id, l.from.depth + t * (l.to.depth - l.from.depth));
    }
  }
  return best;
}

const Mark* mark_for(const Constellation& graph, const Pick& pick) {
  if (pick.kind == DrawKind::kNode) {
    for (const GraphNode& n : graph.nodes)
      if (n.id == pick.id) return &n.mark;
  } else {
    for (const GraphEdge& e : graph.edges)
      if (e.id == pick.id) return &e.mark;
  }
  return nullptr;
}

namespace {

// Distance from (px, py) to the nearest point of `box` (0 inside it).
double box_distance(const LabelBox& box, double px, double py) {
  const double dx = std::max({box.x - px, 0.0, px - (box.x + box.width)});
  const double dy = std::max({box.y - py, 0.0, py - (box.y + box.height)});
  return std::hypot(dx, dy);
}

bool boxes_overlap(const LabelBox& a, const LabelBox& b) {
  return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height && b.y < a.y + a.height;
}

}  // namespace

std::vector<std::optional<LabelBox>> place_labels(const Scene& scene, const Frame& frame,
                                                  const std::vector<LabelSize>& sizes) {
  const std::size_t count = frame.nodes.size();
  std::vector<std::optional<LabelBox>> out(count);
  if (sizes.size() != count) return out;
  constexpr double kGap = 3.0;
  auto radius_of = [&](std::size_t i) { return std::max(3.0, frame.nodes[i].radius_px); };

  std::optional<Projected> hub;
  for (const FrameNode& fn : frame.nodes)
    if (scene.nodes[fn.index].hub) hub = fn.center;

  std::vector<std::size_t> order(count);
  for (std::size_t i = 0; i < count; ++i) order[i] = i;
  std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
    const bool a_hub = scene.nodes[frame.nodes[a].index].hub;
    const bool b_hub = scene.nodes[frame.nodes[b].index].hub;
    if (a_hub != b_hub) return a_hub;
    return frame.nodes[a].center.depth < frame.nodes[b].center.depth;
  });

  std::vector<LabelBox> taken;
  auto fits = [&](const LabelBox& box, std::size_t own) {
    if (box.x < 1 || box.y < 1 || box.x + box.width > frame.width - 1 || box.y + box.height > frame.height - 1)
      return false;
    for (const LabelBox& t : taken)
      if (boxes_overlap(t, box)) return false;
    const FrameNode& mine = frame.nodes[own];
    const double own_gap = box_distance(box, mine.center.x, mine.center.y) - radius_of(own);
    for (std::size_t j = 0; j < count; ++j) {
      if (j == own) continue;
      const FrameNode& other = frame.nodes[j];
      const double gap = box_distance(box, other.center.x, other.center.y) - radius_of(j);
      if (gap < std::max(0.0, own_gap) + kLabelClearance) return false;
    }
    return true;
  };

  for (const std::size_t i : order) {
    const FrameNode& fn = frame.nodes[i];
    const LabelSize& size = sizes[i];
    const double w = size.width;
    const double h = size.height;
    const double cx = fn.center.x;
    const double cy = fn.center.y;
    const double r = radius_of(i);
    std::vector<LabelBox> spots;
    if (hub && !scene.nodes[fn.index].hub) {
      const double dx = cx - hub->x;
      const double dy = cy - hub->y;
      const double len = std::hypot(dx, dy);
      if (len > 1e-6) {
        const double ux = dx / len;
        const double uy = dy / len;
        // Push the box's centre out until its edge clears the sphere by kGap.
        const double reach = r + kGap + std::abs(ux) * w / 2 + std::abs(uy) * h / 2;
        spots.push_back({cx + ux * reach - w / 2, cy + uy * reach - h / 2, w, h});
      }
    }
    spots.push_back({cx - w / 2, cy + r + kGap, w, h});
    spots.push_back({cx - w / 2, cy - r - kGap - h, w, h});
    spots.push_back({cx + r + kGap + 1, cy - h / 2, w, h});
    spots.push_back({cx - r - kGap - 1 - w, cy - h / 2, w, h});

    std::optional<LabelBox> chosen;
    for (const LabelBox& spot : spots) {
      if (fits(spot, i)) {
        chosen = spot;
        break;
      }
    }
    if (!chosen && size.must) {
      LabelBox spot = spots.front();
      spot.x = std::clamp(spot.x, 2.0, std::max(2.0, frame.width - w - 2.0));
      spot.y = std::clamp(spot.y, 2.0, std::max(2.0, frame.height - h - 2.0));
      chosen = spot;
    }
    if (!chosen) continue;
    taken.push_back(*chosen);
    out[i] = chosen;
  }
  return out;
}

}  // namespace rp::dashboard::ca_topology
