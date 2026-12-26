#include "screens/figure_lab/view3d/figure_mesh.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "screens/atlas/buildings/atlas_building_mesh.hpp"
#include "screens/figure_lab/view3d/figure_slice.hpp"
#include "screens/figure_lab/view3d/proportion_edit.hpp"

namespace rp::dashboard::figure_lab {

namespace {

// Median of `values` (reordered in place); 0 when empty.
double median(std::vector<float>& values) {
  if (values.empty()) return 0.0;
  const auto mid = values.begin() + static_cast<std::ptrdiff_t>(values.size() / 2);
  std::nth_element(values.begin(), mid, values.end());
  const double upper = *mid;
  if (values.size() % 2 == 1) return upper;
  // Even count: average with the largest value below the middle.
  const double lower = *std::max_element(values.begin(), mid);
  return 0.5 * (lower + upper);
}

// Moves the floor to y = 0 and the torso's median x/z to the centre line, then fills the
// extents. `positions` is a triangle soup.
void place_figure(FigureMesh& f) {
  const std::size_t n = f.positions.size() / 3;
  if (n == 0) return;
  float min_y = std::numeric_limits<float>::infinity();
  float max_y = -std::numeric_limits<float>::infinity();
  for (std::size_t i = 0; i < n; ++i) {
    min_y = std::min(min_y, f.positions[i * 3 + 1]);
    max_y = std::max(max_y, f.positions[i * 3 + 1]);
  }
  const double h = static_cast<double>(max_y) - static_cast<double>(min_y);
  for (std::size_t i = 0; i < n; ++i) f.positions[i * 3 + 1] -= min_y;
  f.height = h;

  // Centre: the largest solid part of three torso cuts (the body's cross-section beats a
  // ponytail or a prop however densely those are meshed), averaged.
  double sum_x = 0, sum_z = 0;
  int cuts = 0;
  if (h > 0) {
    for (double at : {0.55, 0.62, 0.70}) {
      const FigureSlice s = slice_figure(f, at * h, h);
      if (s.parts.empty()) continue;
      const SlicePart& p = s.parts.front();
      sum_x += 0.5 * (p.min_x + p.max_x);
      sum_z += 0.5 * (p.min_z + p.max_z);
      ++cuts;
    }
  }
  float cx = 0, cz = 0;
  if (cuts > 0) {
    cx = static_cast<float>(sum_x / cuts);
    cz = static_cast<float>(sum_z / cuts);
  } else {
    // No closed cross-section: the median x and z of the torso's vertices.
    std::vector<float> xs, zs;
    for (std::size_t i = 0; i < n; ++i) {
      const float y = f.positions[i * 3 + 1];
      if (y < 0.45 * h || y > 0.80 * h) continue;
      xs.push_back(f.positions[i * 3]);
      zs.push_back(f.positions[i * 3 + 2]);
    }
    cx = static_cast<float>(median(xs));
    cz = static_cast<float>(median(zs));
  }
  f.origin = {cx, min_y, cz};
  double radius_sq = 0;
  double min_x = std::numeric_limits<double>::infinity(), max_x = -min_x;
  double min_z = min_x, max_z = -min_x;
  for (std::size_t i = 0; i < n; ++i) {
    float& x = f.positions[i * 3];
    float& z = f.positions[i * 3 + 2];
    x -= cx;
    z -= cz;
    radius_sq = std::max(radius_sq, static_cast<double>(x) * x + static_cast<double>(z) * z);
    min_x = std::min(min_x, static_cast<double>(x));
    max_x = std::max(max_x, static_cast<double>(x));
    min_z = std::min(min_z, static_cast<double>(z));
    max_z = std::max(max_z, static_cast<double>(z));
  }
  f.min_x = min_x;
  f.max_x = max_x;
  f.min_z = min_z;
  f.max_z = max_z;
  f.radius = std::sqrt(radius_sq);
}

bool from_mesh_data(atlas_buildings::MeshData& mesh, FigureMesh& out, std::string* error) {
  out = FigureMesh{};
  if (mesh.empty()) {
    if (error) *error = "the model has no triangles";
    return false;
  }
  out.positions = std::move(mesh.positions);
  out.tri_material = std::move(mesh.tri_material);
  out.truncated = mesh.truncated;
  out.colours.reserve(mesh.materials.size());
  for (const auto& m : mesh.materials) {
    out.colours.push_back({m.base[0], m.base[1], m.base[2]});
  }
  if (out.colours.empty()) out.colours.push_back({0.8f, 0.8f, 0.8f});
  place_figure(out);
  if (out.height <= 0) {
    if (error) *error = "the model has no height";
    out = FigureMesh{};
    return false;
  }
  return true;
}

}  // namespace

bool load_figure_glb(const std::filesystem::path& path, FigureMesh& out, std::string* error,
                     int max_triangles) {
  atlas_buildings::MeshData mesh;
  if (!atlas_buildings::load_glb_mesh(path, mesh, error, max_triangles)) {
    out = FigureMesh{};
    return false;
  }
  return from_mesh_data(mesh, out, error);
}

bool parse_figure_glb(const std::vector<std::uint8_t>& bytes, FigureMesh& out, std::string* error,
                      int max_triangles) {
  atlas_buildings::MeshData mesh;
  if (!atlas_buildings::parse_glb_mesh(bytes, mesh, error, max_triangles)) {
    out = FigureMesh{};
    return false;
  }
  return from_mesh_data(mesh, out, error);
}

FigureMesh figure_from_triangles(std::vector<float> positions, bool truncated) {
  FigureMesh f;
  positions.resize(positions.size() - positions.size() % 9);
  f.positions = std::move(positions);
  f.tri_material.assign(f.positions.size() / 9, 0);
  f.colours.push_back({0.8f, 0.8f, 0.8f});
  f.truncated = truncated;
  place_figure(f);
  return f;
}

FigureMesh apply_profile(const FigureMesh& figure, const FigureProfile& profile) {
  return deform_figure(figure, {profile, figure.origin, 0, figure.height});
}

FigureMesh deform_figure(const FigureMesh& figure, const ProportionEdit& edit) {
  if (figure.empty() || !edit.valid()) return {};
  FigureMesh out;
  out.origin = figure.origin;
  out.tri_material = figure.tri_material;
  out.colours = figure.colours;
  out.truncated = figure.truncated;
  out.positions.resize(figure.positions.size());
  const double h = figure.height;
  const std::size_t n = figure.positions.size() / 3;
  double radius_sq = 0;
  double min_x = std::numeric_limits<double>::infinity(), max_x = -min_x;
  double min_z = min_x, max_z = -min_x;
  for (std::size_t i = 0; i < n; ++i) {
    const Point3 p{figure.positions[i * 3], figure.positions[i * 3 + 1], figure.positions[i * 3 + 2]};
    const Point3 q = edit.figure_point(p);
    out.positions[i * 3] = static_cast<float>(q.x);
    out.positions[i * 3 + 1] = static_cast<float>(q.y);
    out.positions[i * 3 + 2] = static_cast<float>(q.z);
    radius_sq = std::max(radius_sq, q.x * q.x + q.z * q.z);
    min_x = std::min(min_x, q.x);
    max_x = std::max(max_x, q.x);
    min_z = std::min(min_z, q.z);
    max_z = std::max(max_z, q.z);
  }
  out.height = h + edit.span * (edit.profile.height_scale - 1.);
  if (n > 0) {
    out.min_x = min_x;
    out.max_x = max_x;
    out.min_z = min_z;
    out.max_z = max_z;
    out.radius = std::sqrt(radius_sq);
  }
  return out;
}

}  // namespace rp::dashboard::figure_lab
