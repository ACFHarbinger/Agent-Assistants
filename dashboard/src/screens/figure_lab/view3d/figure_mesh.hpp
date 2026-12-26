#pragma once
// Figure Lab 3D (VIZ-STUDIO): a character GLB as a figure that stands on the floor. Qt-free.
//
// The mesh is read with the Atlas GLB reader (load_glb_mesh), which applies node transforms
// and reads every triangle primitive. It is then placed so that:
//   - the floor is y = 0 (the lowest vertex) and the crown is y = height;
//   - the centre line is x = 0, z = 0: the middle of the largest solid part of the cuts at
//     55, 62 and 70 % of the height (the torso), averaged. A prop held to one side or a
//     ponytail behind is a smaller cross-section however densely it is meshed, so it does
//     not pull the line that FigureProfile scales about. With no closed cut, the median x
//     and z of the vertices between 45 and 80 % of the height are used instead.
// Units are the file's own: Tripo meshes are about 1.0 high, Kimi meshes are metres.
//
// A mesh read with fewer triangles than the file holds is `truncated`; every reading taken
// from it is then unreliable (see figure_measure.hpp).

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "screens/figure_lab/core/figure_profile.hpp"

namespace rp::dashboard::figure_lab {

// Tripo meshes are 300k triangles; the Atlas reader's default of 200000 cuts them short.
inline constexpr int kFigureMaxTriangles = 1000000;

struct FigureMesh {
  std::vector<float> positions;              // 9 floats per triangle, figure space
  std::vector<std::uint16_t> tri_material;   // one index into `colours` per triangle
  std::vector<std::array<float, 3>> colours; // linear base colour per material
  double height = 0;                         // crown y (floor is 0)
  double min_x = 0, max_x = 0, min_z = 0, max_z = 0;
  double radius = 0;                         // furthest vertex from the centre line (x, z)
  bool truncated = false;                    // the reader hit its triangle cap
  Point3 origin{};                           // figure-space zero in the original GLB scene

  int triangle_count() const { return static_cast<int>(tri_material.size()); }
  bool empty() const { return tri_material.empty() || height <= 0; }
};

// Reads a GLB file or GLB bytes and places the figure (see above). False, with a reason in
// `error`, when the file cannot be read or has no triangles.
bool load_figure_glb(const std::filesystem::path& path, FigureMesh& out, std::string* error = nullptr,
                     int max_triangles = kFigureMaxTriangles);
bool parse_figure_glb(const std::vector<std::uint8_t>& bytes, FigureMesh& out,
                      std::string* error = nullptr, int max_triangles = kFigureMaxTriangles);

// A figure from a bare triangle soup (9 floats per triangle, one grey material), placed the
// same way. Used by tests and by anything that already has triangles.
FigureMesh figure_from_triangles(std::vector<float> positions, bool truncated = false);

// The figure with `profile` applied to every vertex (FigureProfile apply(), with the band
// heights taken from this figure's own height). Colours and the truncated flag carry over.
FigureMesh apply_profile(const FigureMesh& figure, const FigureProfile& profile);

}  // namespace rp::dashboard::figure_lab
