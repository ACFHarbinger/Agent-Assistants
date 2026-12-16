#pragma once
// Synthetic meshes for the Figure Lab 3D tests: elliptic cylinders, a mannequin built from
// them, and a minimal GLB writer (one mesh, float32 POSITION, no indices). Nothing here is a
// real character.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <locale>
#include <sstream>
#include <string>
#include <vector>

namespace figlab_test {

inline constexpr double kPi = 3.14159265358979323846;

inline void push_tri(std::vector<float>& out, double ax, double ay, double az, double bx, double by, double bz,
                     double cx, double cy, double cz) {
  for (double v : {ax, ay, az, bx, by, bz, cx, cy, cz}) out.push_back(static_cast<float>(v));
}

// A closed elliptic cylinder around (cx, cz) from y0 to y1, turned by `yaw` radians, with
// `seg` sides and `rings` rows of quads. Angle 0 and pi lie on the x axis.
inline void cylinder(std::vector<float>& out, double cx, double cz, double rx, double rz, double y0, double y1,
                     int seg = 64, int rings = 24, double yaw = 0) {
  auto pt = [&](int i, double& x, double& z) {
    const double a = 2 * kPi * i / seg;
    const double px = rx * std::cos(a), pz = rz * std::sin(a);
    x = cx + px * std::cos(yaw) - pz * std::sin(yaw);
    z = cz + px * std::sin(yaw) + pz * std::cos(yaw);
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
  for (int i = 0; i < seg; ++i) {
    double x0, z0, x1, z1;
    pt(i, x0, z0);
    pt(i + 1, x1, z1);
    push_tri(out, cx, y0, cz, x1, y0, z1, x0, y0, z0);
    push_tri(out, cx, y1, cz, x0, y1, z0, x1, y1, z1);
  }
}

// A 1.7-unit mannequin of stacked ellipses: legs, hips, waist, bust, shoulders, neck, head,
// and two arms hanging clear of the torso from the shoulders to below the hips.
inline std::vector<float> mannequin(double H = 1.7) {
  std::vector<float> t;
  cylinder(t, 0.09 * H / 1.7, 0, 0.065, 0.07, 0.00 * H, 0.47 * H);   // legs
  cylinder(t, -0.09 * H / 1.7, 0, 0.065, 0.07, 0.00 * H, 0.47 * H);
  cylinder(t, 0, 0, 0.170, 0.115, 0.46 * H, 0.57 * H);               // hips
  cylinder(t, 0, 0, 0.130, 0.095, 0.57 * H, 0.67 * H);               // waist
  cylinder(t, 0, 0.01, 0.160, 0.120, 0.67 * H, 0.78 * H);            // bust
  cylinder(t, 0, 0, 0.185, 0.100, 0.78 * H, 0.83 * H);               // shoulders
  cylinder(t, 0, 0, 0.050, 0.050, 0.83 * H, 0.87 * H);               // neck
  cylinder(t, 0, 0.01, 0.095, 0.110, 0.87 * H, 1.00 * H);            // head
  cylinder(t, 0.25, 0, 0.040, 0.045, 0.44 * H, 0.81 * H);            // arms
  cylinder(t, -0.25, 0, 0.040, 0.045, 0.44 * H, 0.81 * H);
  return t;
}

// A number in the classic locale (QApplication may set a decimal-comma LC_NUMERIC).
inline std::string json_num(double v) {
  std::ostringstream os;
  os.imbue(std::locale::classic());
  os.precision(9);
  os << v;
  return os.str();
}

inline std::vector<std::uint8_t> make_glb(const std::vector<float>& positions) {
  const std::size_t vcount = positions.size() / 3;
  float mn[3] = {1e30f, 1e30f, 1e30f}, mx[3] = {-1e30f, -1e30f, -1e30f};
  for (std::size_t i = 0; i < vcount; ++i) {
    for (std::size_t k = 0; k < 3; ++k) {
      mn[k] = std::min(mn[k], positions[i * 3 + k]);
      mx[k] = std::max(mx[k], positions[i * 3 + k]);
    }
  }
  const std::size_t bin_len = positions.size() * 4;
  std::string json = "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],"
                     "\"nodes\":[{\"mesh\":0}],\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0}}]}],"
                     "\"buffers\":[{\"byteLength\":" + std::to_string(bin_len) + "}],"
                     "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":" + std::to_string(bin_len) + "}],"
                     "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":" + std::to_string(vcount) +
                     ",\"type\":\"VEC3\",\"min\":[" + json_num(mn[0]) + "," + json_num(mn[1]) + "," +
                     json_num(mn[2]) + "],\"max\":[" + json_num(mx[0]) + "," + json_num(mx[1]) + "," +
                     json_num(mx[2]) + "]}]}";
  while (json.size() % 4) json.push_back(' ');
  std::vector<std::uint8_t> out;
  auto u32 = [&](std::uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>((v >> (8 * i)) & 0xffu));
  };
  const std::uint32_t total = static_cast<std::uint32_t>(12 + 8 + json.size() + 8 + bin_len);
  u32(0x46546C67u);  // "glTF"
  u32(2);
  u32(total);
  u32(static_cast<std::uint32_t>(json.size()));
  u32(0x4E4F534Au);  // "JSON"
  out.insert(out.end(), json.begin(), json.end());
  u32(static_cast<std::uint32_t>(bin_len));
  u32(0x004E4942u);  // "BIN\0"
  const std::size_t at = out.size();
  out.resize(at + bin_len);
  std::memcpy(out.data() + at, positions.data(), bin_len);
  return out;
}

}  // namespace figlab_test
