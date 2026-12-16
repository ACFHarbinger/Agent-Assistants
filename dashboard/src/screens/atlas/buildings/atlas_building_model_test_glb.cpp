// Architectural test GLB writer.
#include "screens/atlas/buildings/atlas_building_model.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <initializer_list>
#include <iomanip>
#include <locale>
#include <sstream>

#include "screens/atlas/buildings/atlas_building_model_detail.hpp"

namespace rp::dashboard::atlas_buildings {

namespace {

using namespace detail_building_model;

void write_u32_le(std::vector<uint8_t>& buf, uint32_t v) {
  buf.push_back(static_cast<uint8_t>(v & 0xFFu));
  buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
  buf.push_back(static_cast<uint8_t>((v >> 16) & 0xFFu));
  buf.push_back(static_cast<uint8_t>((v >> 24) & 0xFFu));
}

void write_f32_le(std::vector<uint8_t>& buf, float v) {
  uint32_t bits = 0;
  std::memcpy(&bits, &v, sizeof(bits));
  write_u32_le(buf, bits);
}

void write_u16_le(std::vector<uint8_t>& buf, uint16_t v) {
  buf.push_back(static_cast<uint8_t>(v & 0xFFu));
  buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
}

// Lightweight mesh builder used solely by `write_architectural_test_glb`.
struct PrimMesh {
  std::vector<float> positions;
  std::vector<float> normals;
  std::vector<uint16_t> indices;
  std::array<float, 3> min_p{1e9f, 1e9f, 1e9f};
  std::array<float, 3> max_p{-1e9f, -1e9f, -1e9f};

  uint16_t add_vert(float x, float y, float z, float nx, float ny, float nz) {
    const uint16_t idx = static_cast<uint16_t>(positions.size() / 3);
    positions.push_back(x);
    positions.push_back(y);
    positions.push_back(z);
    normals.push_back(nx);
    normals.push_back(ny);
    normals.push_back(nz);
    min_p[0] = std::min(min_p[0], x);
    min_p[1] = std::min(min_p[1], y);
    min_p[2] = std::min(min_p[2], z);
    max_p[0] = std::max(max_p[0], x);
    max_p[1] = std::max(max_p[1], y);
    max_p[2] = std::max(max_p[2], z);
    return idx;
  }

  void add_tri(std::array<float, 3> a, std::array<float, 3> b, std::array<float, 3> c) {
    const float ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2];
    const float vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
    float nx = uy * vz - uz * vy;
    float ny = uz * vx - ux * vz;
    float nz = ux * vy - uy * vx;
    const float len = std::sqrt(nx * nx + ny * ny + nz * nz);
    if (len > 1e-6f) {
      nx /= len;
      ny /= len;
      nz /= len;
    } else {
      nx = 0.f;
      ny = 1.f;
      nz = 0.f;
    }
    const uint16_t ia = add_vert(a[0], a[1], a[2], nx, ny, nz);
    const uint16_t ib = add_vert(b[0], b[1], b[2], nx, ny, nz);
    const uint16_t ic = add_vert(c[0], c[1], c[2], nx, ny, nz);
    indices.push_back(ia);
    indices.push_back(ib);
    indices.push_back(ic);
  }

  void add_quad(std::array<float, 3> a, std::array<float, 3> b, std::array<float, 3> c,
                std::array<float, 3> d) {
    add_tri(a, b, c);
    add_tri(a, c, d);
  }

  void add_box(float cx, float y0, float cz, float wx, float wy, float wz) {
    const float x0 = cx - wx * 0.5f, x1 = cx + wx * 0.5f;
    const float y1 = y0 + wy;
    const float z0 = cz - wz * 0.5f, z1 = cz + wz * 0.5f;
    // +Z front
    add_quad({x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1});
    // -Z back
    add_quad({x1, y0, z0}, {x0, y0, z0}, {x0, y1, z0}, {x1, y1, z0});
    // +X right
    add_quad({x1, y0, z1}, {x1, y0, z0}, {x1, y1, z0}, {x1, y1, z1});
    // -X left
    add_quad({x0, y0, z0}, {x0, y0, z1}, {x0, y1, z1}, {x0, y1, z0});
    // +Y top
    add_quad({x0, y1, z1}, {x1, y1, z1}, {x1, y1, z0}, {x0, y1, z0});
    // -Y bottom
    add_quad({x0, y0, z0}, {x1, y0, z0}, {x1, y0, z1}, {x0, y0, z1});
  }

  void add_pitched_roof(float cx, float y0, float cz, float wx, float ridge_h, float wz) {
    const float x0 = cx - wx * 0.5f, x1 = cx + wx * 0.5f;
    const float z0 = cz - wz * 0.5f, z1 = cz + wz * 0.5f;
    const float yr = y0 + ridge_h;
    // Left slope (-X to ridge)
    add_quad({x0, y0, z0}, {x0, y0, z1}, {cx, yr, z1}, {cx, yr, z0});
    // Right slope (+X to ridge)
    add_quad({x1, y0, z1}, {x1, y0, z0}, {cx, yr, z0}, {cx, yr, z1});
    // Front gable (+Z)
    add_tri({x0, y0, z1}, {x1, y0, z1}, {cx, yr, z1});
    // Back gable (-Z)
    add_tri({x1, y0, z0}, {x0, y0, z0}, {cx, yr, z0});
  }

  void add_pyramid(float cx, float y0, float cz, float radius, float h, int sides) {
    const std::array<float, 3> apex{cx, y0 + h, cz};
    for (int i = 0; i < sides; ++i) {
      const float a0 = static_cast<float>(2.0 * kPi * i / sides);
      const float a1 = static_cast<float>(2.0 * kPi * (i + 1) / sides);
      const std::array<float, 3> p0{cx + radius * std::cos(a0), y0, cz + radius * std::sin(a0)};
      const std::array<float, 3> p1{cx + radius * std::cos(a1), y0, cz + radius * std::sin(a1)};
      add_tri(p1, p0, apex);
    }
  }
};

}  // namespace

bool write_architectural_test_glb(const std::filesystem::path& out_path, int variant,
                                  std::string* error_out, int lod_level) {
  PrimMesh masonry;
  PrimMesh lanterns;
  const int lod = std::clamp(lod_level, 0, 2);

  auto add_front_door = [&](float cx, float z_front, float width, float height) {
    if (lod > 1) return;
    lanterns.add_box(cx, 0.25f, z_front, width, height, 0.10f);
  };
  auto add_front_windows = [&](std::initializer_list<float> xs, float z_front, float y0, float w,
                               float h) {
    if (lod > 1) return;
    for (float wx : xs) lanterns.add_box(wx, y0, z_front, w, h, 0.08f);
  };

  if (variant == 1) {
    // Variant 1: Velvet Salon Wing — grand salon hall + portico + twin flanking spires.
    masonry.add_box(0.0f, 0.0f, 0.0f, 7.2f, 3.0f, 4.6f);
    masonry.add_pitched_roof(0.0f, 3.0f, 0.0f, 7.8f, 1.8f, 5.0f);
    if (lod < 2) {
      masonry.add_box(0.0f, 0.0f, 2.7f, 2.4f, 2.4f, 1.2f);
      masonry.add_pitched_roof(0.0f, 2.4f, 2.7f, 2.8f, 0.9f, 1.4f);
      masonry.add_box(-3.8f, 0.0f, 1.6f, 1.5f, 4.4f, 1.5f);
      masonry.add_pyramid(-3.8f, 4.4f, 1.6f, 1.15f, 2.1f, 8);
      masonry.add_box(3.8f, 0.0f, 1.6f, 1.5f, 4.4f, 1.5f);
      masonry.add_pyramid(3.8f, 4.4f, 1.6f, 1.15f, 2.1f, 8);
    }
    add_front_windows({-2.4f, -1.2f, 1.2f, 2.4f}, 2.34f, 0.8f, 0.52f, 1.55f);
    add_front_door(0.0f, 3.34f, 1.1f, 1.75f);
  } else if (variant == 2) {
    // Island harbour town: warehouse block, pitched roof, dock, arched door, three windows.
    masonry.add_box(0.0f, 0.0f, 0.0f, 10.0f, 4.2f, 7.0f);
    masonry.add_pitched_roof(0.0f, 4.2f, 0.0f, 10.6f, 2.0f, 7.4f);
    if (lod < 2) {
      masonry.add_box(0.0f, 0.0f, 4.2f, 4.0f, 1.1f, 2.4f);  // dock apron
      masonry.add_box(-5.6f, 0.0f, 0.6f, 1.4f, 5.4f, 1.4f);  // harbour crane tower
      masonry.add_box(5.2f, 0.0f, -1.4f, 1.8f, 2.2f, 2.6f);  // storehouse
    }
    add_front_door(-2.4f, 3.54f, 1.5f, 2.4f);
    add_front_windows({0.6f, 2.4f, 4.0f}, 3.54f, 1.35f, 0.70f, 1.45f);
  } else if (variant == 3) {
    // Academy courtyard: two-storey limestone, arched door, three arched windows (Kimi counts).
    masonry.add_box(0.0f, 0.0f, 0.0f, 8.0f, 7.2f, 5.0f);
    masonry.add_pitched_roof(0.0f, 7.2f, 0.0f, 8.6f, 1.9f, 5.4f);
    if (lod < 2) {
      masonry.add_box(0.0f, 3.6f, 2.7f, 3.2f, 0.18f, 1.1f);  // balcony slab
      masonry.add_box(-2.6f, 0.0f, 2.55f, 0.28f, 3.6f, 0.28f);
      masonry.add_box(2.6f, 0.0f, 2.55f, 0.28f, 3.6f, 0.28f);
    }
    add_front_door(-2.1f, 2.54f, 1.5f, 2.5f);
    add_front_windows({1.4f}, 2.54f, 1.15f, 1.15f, 1.55f);
    if (lod == 0) {
      lanterns.add_box(-2.1f, 4.05f, 2.54f, 1.20f, 1.55f, 0.08f);
      lanterns.add_box(1.4f, 4.05f, 2.54f, 1.20f, 1.55f, 0.08f);  // occupied upper-right
    }
  } else if (variant == 4) {
    // Gallery hall: long nave, lantern roof, door, window rhythm.
    masonry.add_box(0.0f, 0.0f, 0.0f, 12.0f, 4.6f, 5.6f);
    masonry.add_pitched_roof(0.0f, 4.6f, 0.0f, 12.6f, 2.2f, 6.0f);
    if (lod < 2) {
      masonry.add_box(0.0f, 4.6f, 0.0f, 2.2f, 1.6f, 2.2f);
      masonry.add_pyramid(0.0f, 6.2f, 0.0f, 1.4f, 1.8f, 8);
    }
    add_front_door(0.0f, 2.84f, 1.4f, 2.3f);
    add_front_windows({-4.2f, -2.1f, 2.1f, 4.2f}, 2.84f, 1.1f, 0.85f, 1.7f);
  } else {
    // Variant 0: Main Duelling Hall (The Iron Conservatory).
    masonry.add_box(0.0f, 0.0f, 0.0f, 6.4f, 3.6f, 5.2f);
    masonry.add_pitched_roof(0.0f, 3.6f, 0.0f, 7.0f, 2.3f, 5.6f);
    if (lod < 2) {
      masonry.add_box(0.0f, 5.0f, 0.0f, 1.3f, 1.8f, 1.3f);
      masonry.add_pyramid(0.0f, 6.8f, 0.0f, 0.95f, 2.4f, 6);
      masonry.add_box(-4.2f, 0.0f, 0.4f, 2.2f, 2.4f, 2.4f);
      masonry.add_pyramid(-4.2f, 2.4f, 0.4f, 1.65f, 1.3f, 8);
    }
    if (lod == 0) {
      for (float bx : {-2.9f, -1.0f, 1.0f, 2.9f}) {
        masonry.add_box(bx, 0.0f, 2.72f, 0.32f, 3.3f, 0.32f);
        masonry.add_box(bx, 0.0f, -2.72f, 0.32f, 3.3f, 0.32f);
      }
    }
    add_front_windows({-1.95f, 0.0f, 1.95f}, 2.64f, 0.75f, 0.56f, 2.15f);
    add_front_door(0.0f, 2.64f, 0.56f, 2.15f);
  }

  if (lanterns.indices.empty()) {
    lanterns.add_box(0.0f, 1.2f, 2.2f, 0.4f, 0.8f, 0.06f);
  }

  // Pack binary buffer (aligned to 4-byte boundaries per glTF 2.0 §3.6.2.4).
  std::vector<uint8_t> bin;
  struct ViewInfo {
    std::size_t pos_off, pos_len, pos_count;
    std::size_t nrm_off, nrm_len;
    std::size_t idx_off, idx_len, idx_count;
    std::array<float, 3> min_p, max_p;
  };

  auto pack_mesh = [&](const PrimMesh& m) -> ViewInfo {
    ViewInfo vi{};
    auto align4 = [&]() {
      while (bin.size() % 4 != 0) bin.push_back(0);
    };
    align4();
    vi.pos_off = bin.size();
    for (float f : m.positions) write_f32_le(bin, f);
    vi.pos_len = bin.size() - vi.pos_off;
    vi.pos_count = m.positions.size() / 3;

    align4();
    vi.nrm_off = bin.size();
    for (float f : m.normals) write_f32_le(bin, f);
    vi.nrm_len = bin.size() - vi.nrm_off;

    align4();
    vi.idx_off = bin.size();
    for (uint16_t ix : m.indices) write_u16_le(bin, ix);
    vi.idx_len = bin.size() - vi.idx_off;
    vi.idx_count = m.indices.size();
    vi.min_p = m.min_p;
    vi.max_p = m.max_p;
    return vi;
  };

  const ViewInfo v0 = pack_mesh(masonry);
  const ViewInfo v1 = pack_mesh(lanterns);
  while (bin.size() % 4 != 0) bin.push_back(0);

  // Build C-locale JSON chunk verbatim.
  std::ostringstream js;
  js.imbue(std::locale::classic());
  js << std::fixed << std::setprecision(4);
  const char* wall_col = (variant == 1) ? "[0.36,0.23,0.28,1.0]" : "[0.25,0.23,0.31,1.0]";

  js << "{"
     << "\"asset\":{\"version\":\"2.0\",\"generator\":\"RoguePlayAtlasTestGlb\"},"
     << "\"scene\":0,\"scenes\":[{\"nodes\":[0]}],"
     << "\"nodes\":[{\"name\":\"BuildingRoot\",\"mesh\":0}],"
     << "\"materials\":["
     << "{\"name\":\"StoneMasonry\",\"pbrMetallicRoughness\":{\"baseColorFactor\":" << wall_col
     << ",\"metallicFactor\":0.12,\"roughnessFactor\":0.78}},"
     << "{\"name\":\"WarmLanternGlass\",\"pbrMetallicRoughness\":{\"baseColorFactor\":[0.96,0.74,0.36,1.0],"
     << "\"metallicFactor\":0.10,\"roughnessFactor\":0.30},\"emissiveFactor\":[0.82,0.56,0.20]}"
     << "],"
     << "\"meshes\":[{\"name\":\"ArchitecturalBuilding\",\"primitives\":["
     << "{\"attributes\":{\"POSITION\":0,\"NORMAL\":1},\"indices\":2,\"material\":0},"
     << "{\"attributes\":{\"POSITION\":3,\"NORMAL\":4},\"indices\":5,\"material\":1}"
     << "]}],"
     << "\"buffers\":[{\"byteLength\":" << bin.size() << "}],"
     << "\"bufferViews\":["
     << "{\"buffer\":0,\"byteOffset\":" << v0.pos_off << ",\"byteLength\":" << v0.pos_len << ",\"target\":34962},"
     << "{\"buffer\":0,\"byteOffset\":" << v0.nrm_off << ",\"byteLength\":" << v0.nrm_len << ",\"target\":34962},"
     << "{\"buffer\":0,\"byteOffset\":" << v0.idx_off << ",\"byteLength\":" << v0.idx_len << ",\"target\":34963},"
     << "{\"buffer\":0,\"byteOffset\":" << v1.pos_off << ",\"byteLength\":" << v1.pos_len << ",\"target\":34962},"
     << "{\"buffer\":0,\"byteOffset\":" << v1.nrm_off << ",\"byteLength\":" << v1.nrm_len << ",\"target\":34962},"
     << "{\"buffer\":0,\"byteOffset\":" << v1.idx_off << ",\"byteLength\":" << v1.idx_len << ",\"target\":34963}"
     << "],"
     << "\"accessors\":["
     << "{\"bufferView\":0,\"componentType\":5126,\"count\":" << v0.pos_count << ",\"type\":\"VEC3\","
     << "\"min\":[" << v0.min_p[0] << "," << v0.min_p[1] << "," << v0.min_p[2] << "],"
     << "\"max\":[" << v0.max_p[0] << "," << v0.max_p[1] << "," << v0.max_p[2] << "]},"
     << "{\"bufferView\":1,\"componentType\":5126,\"count\":" << v0.pos_count << ",\"type\":\"VEC3\"},"
     << "{\"bufferView\":2,\"componentType\":5123,\"count\":" << v0.idx_count << ",\"type\":\"SCALAR\"},"
     << "{\"bufferView\":3,\"componentType\":5126,\"count\":" << v1.pos_count << ",\"type\":\"VEC3\","
     << "\"min\":[" << v1.min_p[0] << "," << v1.min_p[1] << "," << v1.min_p[2] << "],"
     << "\"max\":[" << v1.max_p[0] << "," << v1.max_p[1] << "," << v1.max_p[2] << "]},"
     << "{\"bufferView\":4,\"componentType\":5126,\"count\":" << v1.pos_count << ",\"type\":\"VEC3\"},"
     << "{\"bufferView\":5,\"componentType\":5123,\"count\":" << v1.idx_count << ",\"type\":\"SCALAR\"}"
     << "]}";

  std::string json_str = js.str();
  while (json_str.size() % 4 != 0) json_str.push_back(' ');

  const uint32_t total_len =
      static_cast<uint32_t>(12 + 8 + json_str.size() + 8 + bin.size());

  std::vector<uint8_t> glb;
  glb.reserve(total_len);
  // GLB Header (12 bytes)
  write_u32_le(glb, 0x46546C67u);  // "glTF"
  write_u32_le(glb, 2u);           // version 2
  write_u32_le(glb, total_len);
  // Chunk 0: JSON
  write_u32_le(glb, static_cast<uint32_t>(json_str.size()));
  write_u32_le(glb, 0x4E4F534Au);  // "JSON"
  glb.insert(glb.end(), json_str.begin(), json_str.end());
  // Chunk 1: BIN
  write_u32_le(glb, static_cast<uint32_t>(bin.size()));
  write_u32_le(glb, 0x004E4942u);  // "BIN\0"
  glb.insert(glb.end(), bin.begin(), bin.end());

  std::error_code ec;
  if (out_path.has_parent_path()) {
    std::filesystem::create_directories(out_path.parent_path(), ec);
  }
  std::ofstream out(out_path, std::ios::binary | std::ios::trunc);
  if (!out.is_open()) {
    if (error_out) *error_out = "failed to open output GLB path for writing";
    return false;
  }
  out.write(reinterpret_cast<const char*>(glb.data()),
            static_cast<std::streamsize>(glb.size()));
  if (!out.good()) {
    if (error_out) *error_out = "failed while writing GLB bytes";
    return false;
  }
  return true;
}

}  // namespace rp::dashboard::atlas_buildings
