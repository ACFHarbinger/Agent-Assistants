#include "screens/figure_lab/view3d/figure_proxy.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "screens/figure_lab/view3d/figure_slice.hpp"
#include "screens/figure_lab/view3d/figure_stations.hpp"

namespace rp::dashboard::figure_lab {
namespace {

constexpr double kPi = 3.14159265358979323846;

void push_tri(std::vector<float>& out, double ax, double ay, double az, double bx, double by, double bz,
              double cx, double cy, double cz) {
  for (double v : {ax, ay, az, bx, by, bz, cx, cy, cz}) out.push_back(static_cast<float>(v));
}

void cylinder(std::vector<float>& out, double cx, double cz, double rx, double rz, double y0, double y1,
              int seg = 24, int rings = 8) {
  if (y1 <= y0 || rx <= 0 || rz <= 0) return;
  auto pt = [&](int i, double& x, double& z) {
    const double a = 2 * kPi * i / seg;
    x = cx + rx * std::cos(a);
    z = cz + rz * std::sin(a);
  };
  for (int r = 0; r < rings; ++r) {
    const double ya = y0 + (y1 - y0) * r / rings, yb = y0 + (y1 - y0) * (r + 1) / rings;
    for (int i = 0; i < seg; ++i) {
      double x0, z0, x1, z1;
      pt(i, x0, z0);
      pt(i + 1, x1, z1);
      push_tri(out, x0, ya, z0, x1, ya, z1, x1, yb, z1);
      push_tri(out, x0, ya, z0, x1, yb, z1, x0, yb, z0);
    }
  }
}

std::optional<double> half_if(const std::optional<double>& full) {
  if (full && *full > 0) return 0.5 * *full;
  return std::nullopt;
}

}  // namespace

const char* proxy_pose_name(ProxyPose pose) {
  switch (pose) {
    case ProxyPose::Stand: return "stand";
    case ProxyPose::HipShift: return "hip shift";
    case ProxyPose::ArmsOut: return "arms out";
  }
  return "?";
}

MeasuredSpans measure_proxy(const FigureMesh& mesh) {
  MeasuredSpans s;
  if (mesh.empty()) return s;
  s.height = mesh.height;
  s.unit = "units";
  const MeshStations st = derive_stations(mesh);
  auto take = [&](int i, std::optional<double>& w, std::optional<double>& d) {
    const FigureSlice slice =
        slice_figure(mesh, st.band_at[static_cast<std::size_t>(i)] * mesh.height, mesh.height);
    if (slice.empty()) return;
    w = slice.has_body() ? slice.body_width() : slice.width();
    d = slice.has_body() ? slice.body_depth() : slice.depth();
  };
  take(0, s.bust_w, s.bust_d);
  take(1, s.waist_w, s.waist_d);
  take(2, s.hip_w, s.hip_d);
  return s;
}

ProxyBody build_proxy_body(const MeasuredSpans& measured, ProxyPose pose) {
  ProxyBody out;
  out.fitted_from = measured;
  out.pose = pose;
  out.fit.licence = "hand-made procedural proxy; no third-party base mesh";
  if (!measured.height || *measured.height <= 0) {
    out.fit = proxy_fit_note(measured, {});
    out.note = out.fit.note;
    return out;
  }
  const double H = *measured.height;
  const auto bust_rx = half_if(measured.bust_w);
  const auto waist_rx = half_if(measured.waist_w);
  const auto hip_rx = half_if(measured.hip_w);
  const auto bust_rz = half_if(measured.bust_d);
  const auto waist_rz = half_if(measured.waist_d);
  const auto hip_rz = half_if(measured.hip_d);
  const auto shoulder_rx = half_if(measured.shoulder_w);
  const double hip_shift = pose == ProxyPose::HipShift ? 0.03 * H : 0.0;
  const double arm_x = pose == ProxyPose::ArmsOut ? 0.22 * H : 0.15 * H;
  std::vector<float> tris;
  // Scaffold limbs keep the proxy standing. They are not measured B/W/H.
  cylinder(tris, 0.05 * H, 0, 0.035 * H, 0.04 * H, 0.00 * H, 0.47 * H);
  cylinder(tris, -0.05 * H, 0, 0.035 * H, 0.04 * H, 0.00 * H, 0.47 * H);
  auto band = [&](const std::optional<double>& rx, const std::optional<double>& rz, double y0, double y1,
                  double cx, const char* name) {
    if (!rx) {
      out.note += std::string("; ") + name + " width not measured";
      return;
    }
    const double depth = rz ? *rz : *rx;  // circular only when depth is missing
    if (!rz) out.note += std::string("; ") + name + " depth not measured; circular section";
    cylinder(tris, cx, 0, *rx, depth, y0, y1);
  };
  band(hip_rx, hip_rz, 0.46 * H, 0.57 * H, hip_shift, "hips");
  band(waist_rx, waist_rz, 0.57 * H, 0.67 * H, 0, "waist");
  band(bust_rx, bust_rz, 0.67 * H, 0.78 * H, 0, "bust");
  if (shoulder_rx) cylinder(tris, 0, 0, *shoulder_rx, 0.06 * H, 0.78 * H, 0.83 * H);
  else out.note += "; shoulder width not measured";
  cylinder(tris, 0, 0, 0.03 * H, 0.03 * H, 0.83 * H, 0.87 * H);
  cylinder(tris, 0, 0.005 * H, 0.055 * H, 0.065 * H, 0.87 * H, 1.00 * H);
  cylinder(tris, arm_x, 0, 0.025 * H, 0.028 * H, 0.44 * H, 0.81 * H);
  cylinder(tris, -arm_x, 0, 0.025 * H, 0.028 * H, 0.44 * H, 0.81 * H);
  if (tris.empty()) {
    out.fit = proxy_fit_note(measured, {});
    out.note = "proxy not built: no measured band width";
    return out;
  }
  out.mesh = figure_from_triangles(std::move(tris));
  out.read_back = measure_proxy(out.mesh);
  out.fit = proxy_fit_note(measured, out.read_back);
  out.note = std::string("proxy pose ") + proxy_pose_name(pose) + "; " + out.fit.note + out.note;
  return out;
}

FigureMesh cage_onto_mesh(const FigureMesh& character, const FigureMesh& proxy_before,
                          const FigureMesh& proxy_after) {
  if (character.empty() || proxy_before.empty() || proxy_after.empty()) return character;
  FigureMesh out = character;
  const double h = character.height > 0 ? character.height : 1.0;
  constexpr int kRows = 64;
  std::array<double, kRows> sw{}, sd{};
  for (int r = 0; r < kRows; ++r) {
    const double t = (r + 0.5) / kRows;
    const FigureSlice a = slice_figure(proxy_before, t * proxy_before.height, proxy_before.height);
    const FigureSlice b = slice_figure(proxy_after, t * proxy_after.height, proxy_after.height);
    const double aw = a.has_body() ? a.body_width() : a.width();
    const double ad = a.has_body() ? a.body_depth() : a.depth();
    const double bw = b.has_body() ? b.body_width() : b.width();
    const double bd = b.has_body() ? b.body_depth() : b.depth();
    sw[static_cast<std::size_t>(r)] = aw > 1e-9 ? bw / aw : 1.0;
    sd[static_cast<std::size_t>(r)] = ad > 1e-9 ? bd / ad : 1.0;
  }
  const double hs = proxy_before.height > 0 ? proxy_after.height / proxy_before.height : 1.0;
  const std::size_t n = out.positions.size() / 3;
  for (std::size_t i = 0; i < n; ++i) {
    const double t = std::clamp(out.positions[i * 3 + 1] / h, 0.0, 0.999);
    const int r = std::clamp(static_cast<int>(t * kRows), 0, kRows - 1);
    out.positions[i * 3] = static_cast<float>(out.positions[i * 3] * sw[static_cast<std::size_t>(r)]);
    out.positions[i * 3 + 2] = static_cast<float>(out.positions[i * 3 + 2] * sd[static_cast<std::size_t>(r)]);
    out.positions[i * 3 + 1] = static_cast<float>(out.positions[i * 3 + 1] * hs);
  }
  return figure_from_triangles(std::move(out.positions), character.truncated);
}

}  // namespace rp::dashboard::figure_lab
