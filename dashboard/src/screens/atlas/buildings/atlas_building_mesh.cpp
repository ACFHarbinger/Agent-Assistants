#include "screens/atlas/buildings/atlas_building_mesh.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#ifdef RP_MESHOPT_LIBRARY
#include <dlfcn.h>
#endif

#include "screens/atlas/common/atlas_json.hpp"

namespace rp::dashboard::atlas_buildings {
namespace {

using rp::dashboard::atlas_json::JsonParser;
using rp::dashboard::atlas_json::JsonValue;

using Mat4 = std::array<double, 16>;  // column-major, as glTF

constexpr std::uint32_t kGlbMagic = 0x46546C67u;   // "glTF"
constexpr std::uint32_t kChunkJson = 0x4E4F534Au;  // "JSON"
constexpr std::uint32_t kChunkBin = 0x004E4942u;   // "BIN\0"
constexpr int kMaxNodeDepth = 64;

std::uint32_t rd_u32(const std::uint8_t* p) {
  return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
         (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

float rd_f32(const std::uint8_t* p) {
  const std::uint32_t bits = rd_u32(p);
  float f = 0.0f;
  std::memcpy(&f, &bits, sizeof(f));
  return f;
}

Mat4 identity() {
  return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
}

Mat4 mul(const Mat4& a, const Mat4& b) {
  Mat4 r{};
  for (int c = 0; c < 4; ++c) {
    for (int row = 0; row < 4; ++row) {
      double s = 0.0;
      for (int k = 0; k < 4; ++k) s += a[k * 4 + row] * b[c * 4 + k];
      r[c * 4 + row] = s;
    }
  }
  return r;
}

bool read_number_array(const JsonValue* v, double* out, std::size_t n) {
  if (!v || !v->is_array()) return false;
  const auto* arr = v->as_array();
  if (arr->size() < n) return false;
  for (std::size_t i = 0; i < n; ++i) {
    if (!(*arr)[i].is_number()) return false;
    out[i] = (*arr)[i].as_double();
    if (!std::isfinite(out[i])) return false;
  }
  return true;
}

Mat4 node_local_matrix(const JsonValue& node) {
  double m[16];
  if (read_number_array(node.get("matrix"), m, 16)) {
    Mat4 out{};
    for (int i = 0; i < 16; ++i) out[static_cast<std::size_t>(i)] = m[i];
    return out;
  }
  double t[3] = {0, 0, 0};
  double q[4] = {0, 0, 0, 1};
  double s[3] = {1, 1, 1};
  read_number_array(node.get("translation"), t, 3);
  read_number_array(node.get("rotation"), q, 4);
  read_number_array(node.get("scale"), s, 3);
  const double qn = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
  if (qn > 1e-12) {
    for (double& c : q) c /= qn;
  } else {
    q[0] = q[1] = q[2] = 0.0;
    q[3] = 1.0;
  }
  const double x = q[0], y = q[1], z = q[2], w = q[3];
  // Rotation matrix (column-major) times scale, then translation.
  const double r00 = 1 - 2 * (y * y + z * z), r01 = 2 * (x * y - z * w), r02 = 2 * (x * z + y * w);
  const double r10 = 2 * (x * y + z * w), r11 = 1 - 2 * (x * x + z * z), r12 = 2 * (y * z - x * w);
  const double r20 = 2 * (x * z - y * w), r21 = 2 * (y * z + x * w), r22 = 1 - 2 * (x * x + y * y);
  return {r00 * s[0], r10 * s[0], r20 * s[0], 0,  //
          r01 * s[1], r11 * s[1], r21 * s[1], 0,  //
          r02 * s[2], r12 * s[2], r22 * s[2], 0,  //
          t[0],       t[1],       t[2],       1};
}

struct Reader {
  const JsonValue& root;
  const std::uint8_t* bin = nullptr;
  std::size_t bin_size = 0;
  MeshData& out;
  int max_triangles = 0;
  std::string err;
  std::map<int, std::vector<std::uint8_t>> decoded;
  std::size_t decoded_bytes = 0;

#ifdef RP_MESHOPT_LIBRARY
  bool decompress(int key, const JsonValue& ext, double length, std::size_t stride) {
    if (decoded.count(key)) return true;
    const bool indices = ext.str_or("mode") == "TRIANGLES";
    const int count = ext.int_or("count"), size = ext.int_or("byteLength");
    const int offset = ext.int_or("byteOffset");
    if (ext.int_or("buffer", -1) != 0 || count <= 0 || size <= 0 || offset < 0 ||
        std::size_t(offset) + size > bin_size || ext.str_or("filter", "NONE") != "NONE" ||
        ext.int_or("byteStride") != int(stride) || count * double(stride) != length ||
        decoded_bytes + length > 256 * 1024 * 1024 ||
        (indices ? (count % 3 || (stride != 2 && stride != 4)) :
         (ext.str_or("mode") != "ATTRIBUTES" || stride % 4 || stride > 256))) {
      err = "unsupported or invalid meshopt buffer";
      return false;
    }
    using Decode = int (*)(void*, std::size_t, std::size_t, const unsigned char*, std::size_t);
    static void* const library = dlopen(RP_MESHOPT_LIBRARY, RTLD_LOCAL | RTLD_LAZY);
    const auto decode = library ? reinterpret_cast<Decode>(dlsym(library, indices ?
        "meshopt_decodeIndexBuffer" : "meshopt_decodeVertexBuffer")) : nullptr;
    if (!decode) {
      err = "compressed model requires the meshoptimizer library";
      return false;
    }
    auto& buffer = decoded[key];
    buffer.resize(static_cast<std::size_t>(length));
    decoded_bytes += buffer.size();
    if (decode(buffer.data(), count, stride, bin + offset, size) != 0) {
      err = "meshopt decode failed";
      return false;
    }
    return true;
  }
#endif

  const JsonValue* array_item(const char* key, int index) const {
    const JsonValue* arr = root.get(key);
    if (!arr || !arr->is_array() || index < 0) return nullptr;
    const auto* a = arr->as_array();
    if (static_cast<std::size_t>(index) >= a->size()) return nullptr;
    return &(*a)[static_cast<std::size_t>(index)];
  }

  // Resolves an accessor to (base pointer, stride, count, component type).
  bool accessor_span(int acc_index, const char* want_type, const std::uint8_t*& base,
                     std::size_t& stride, std::size_t& count, int& comp_type) {
    const JsonValue* acc = array_item("accessors", acc_index);
    if (!acc || !acc->is_object()) {
      err = "accessor index out of range";
      return false;
    }
    if (acc->get("sparse")) {
      err = "sparse accessors are not supported";
      return false;
    }
    if (acc->str_or("type") != want_type) {
      err = std::string("accessor type is not ") + want_type;
      return false;
    }
    comp_type = acc->int_or("componentType", 0);
    const double count_d = acc->dbl_or("count", -1.0);
    if (!(count_d >= 0.0) || count_d > 1e8) {
      err = "accessor count invalid";
      return false;
    }
    count = static_cast<std::size_t>(count_d);
    std::size_t comp_size = 0;
    switch (comp_type) {
      case 5120:
      case 5121: comp_size = 1; break;
      case 5122:
      case 5123: comp_size = 2; break;
      case 5125:
      case 5126: comp_size = 4; break;
      default:
        err = "unsupported accessor componentType";
        return false;
    }
    const std::size_t ncomp = (std::string(want_type) == "VEC3") ? 3 : 1;
    const std::size_t elem = comp_size * ncomp;

    const JsonValue* bv_idx = acc->get("bufferView");
    if (!bv_idx || !bv_idx->is_number()) {
      err = "accessor without bufferView";
      return false;
    }
    const JsonValue* bv = array_item("bufferViews", bv_idx->as_int(-1));
    if (!bv || !bv->is_object()) {
      err = "bufferView index out of range";
      return false;
    }
    const bool packed = bv->int_or("buffer", 0) != 0;
    const double bv_off = bv->dbl_or("byteOffset", 0.0);
    const double bv_len = bv->dbl_or("byteLength", -1.0);
    const double acc_off = acc->dbl_or("byteOffset", 0.0);
    const double bv_stride = bv->dbl_or("byteStride", 0.0);
    if (bv_off < 0 || bv_len < 0 || acc_off < 0 || acc_off > bv_len ||
        bv_stride < 0 || bv_stride > 256 ||
        (!packed && bv_off + bv_len > static_cast<double>(bin_size))) {
      err = "bufferView range outside BIN chunk";
      return false;
    }
    stride = bv_stride > 0 ? static_cast<std::size_t>(bv_stride) : elem;
    if (stride < elem) {
      err = "byteStride smaller than element";
      return false;
    }
    if (count > 0) {
      const double last_end = acc_off + static_cast<double>(stride) * static_cast<double>(count - 1) +
                              static_cast<double>(elem);
      if (last_end > bv_len) {
        err = "accessor reads past its bufferView";
        return false;
      }
    }
    if (packed) {
#ifdef RP_MESHOPT_LIBRARY
      const auto* ext = bv->get("extensions");
      const auto* codec = ext ? ext->get("EXT_meshopt_compression") : nullptr;
      if (!codec) {
        err = "model needs an external buffer";
        return false;
      }
      const int key = bv_idx->as_int(-1);
      if (!decompress(key, *codec, bv_len, stride)) return false;
      base = decoded.at(key).data() + static_cast<std::size_t>(acc_off);
#else
      err = "external buffer or compressed mesh · meshoptimizer unavailable";
      return false;
#endif
    } else {
      base = bin + static_cast<std::size_t>(bv_off) + static_cast<std::size_t>(acc_off);
    }
    return true;
  }

  std::uint16_t material_slot(const JsonValue& prim, std::size_t default_slot) const {
    const JsonValue* m = prim.get("material");
    if (!m || !m->is_number()) return static_cast<std::uint16_t>(default_slot);
    const int idx = m->as_int(-1);
    if (idx < 0 || static_cast<std::size_t>(idx) >= default_slot) {
      return static_cast<std::uint16_t>(default_slot);
    }
    return static_cast<std::uint16_t>(idx);
  }

  bool emit_primitive(const JsonValue& prim, const Mat4& m, std::size_t default_slot) {
    const int mode = prim.int_or("mode", 4);
    if (mode != 4) return true;  // points / lines / strips: skipped, not an error
    const JsonValue* attrs = prim.get("attributes");
    const JsonValue* pos_idx = attrs ? attrs->get("POSITION") : nullptr;
    if (!pos_idx || !pos_idx->is_number()) return true;

    const std::uint8_t* pbase = nullptr;
    std::size_t pstride = 0, pcount = 0;
    int pcomp = 0;
    if (!accessor_span(pos_idx->as_int(-1), "VEC3", pbase, pstride, pcount, pcomp)) return false;
    if (pcomp == 5125) {
      err = "unsupported POSITION component";
      return false;
    }
    const auto* norm = array_item("accessors", pos_idx->as_int(-1))->get("normalized");
    const bool normalized = norm && norm->is_bool() && std::get<bool>(norm->data);
    const auto position = [pcomp, normalized](const std::uint8_t* v, int axis) -> double {
      if (pcomp == 5126) return rd_f32(v + 4 * axis);
      const bool wide = pcomp == 5122 || pcomp == 5123;
      const bool sign = pcomp == 5120 || pcomp == 5122;
      const int range = wide ? 65536 : 256;
      const auto* p = v + axis * (wide ? 2 : 1);
      int value = p[0] + (wide ? p[1] * 256 : 0);
      if (sign && value >= range / 2) value -= range;
      if (!normalized) return value;
      return std::max(-1., double(value) / ((sign ? range / 2 : range) - 1));
    };

    const std::uint8_t* ibase = nullptr;
    std::size_t istride = 0, icount = pcount;
    int icomp = 0;
    const JsonValue* ind = prim.get("indices");
    const bool indexed = ind && ind->is_number();
    if (indexed && !accessor_span(ind->as_int(-1), "SCALAR", ibase, istride, icount, icomp)) {
      return false;
    }
    if (indexed && icomp != 5121 && icomp != 5123 && icomp != 5125) {
      err = "indices must be unsigned integers";
      return false;
    }

    const std::uint16_t slot = material_slot(prim, default_slot);
    // Mirroring transforms flip the winding; undo it so front faces stay front faces.
    const double det = m[0] * (m[5] * m[10] - m[9] * m[6]) - m[4] * (m[1] * m[10] - m[9] * m[2]) +
                       m[8] * (m[1] * m[6] - m[5] * m[2]);
    const bool flip = det < 0.0;

    auto vertex = [&](std::size_t vi, double* xyz) -> bool {
      if (vi >= pcount) return false;
      const std::uint8_t* p = pbase + vi * pstride;
      const double x = position(p, 0), y = position(p, 1), z = position(p, 2);
      xyz[0] = m[0] * x + m[4] * y + m[8] * z + m[12];
      xyz[1] = m[1] * x + m[5] * y + m[9] * z + m[13];
      xyz[2] = m[2] * x + m[6] * y + m[10] * z + m[14];
      return std::isfinite(xyz[0]) && std::isfinite(xyz[1]) && std::isfinite(xyz[2]);
    };
    auto index_at = [&](std::size_t i) -> std::size_t {
      if (!indexed) return i;
      const std::uint8_t* p = ibase + i * istride;
      switch (icomp) {
        case 5121: return p[0];
        case 5123: return static_cast<std::size_t>(p[0]) | (static_cast<std::size_t>(p[1]) << 8);
        default: return rd_u32(p);
      }
    };

    for (std::size_t t = 0; t + 3 <= icount; t += 3) {
      if (out.triangle_count() >= max_triangles) {
        out.truncated = true;
        return true;
      }
      double v[3][3];
      const std::size_t a = index_at(t);
      const std::size_t b = index_at(t + (flip ? 2 : 1));
      const std::size_t c = index_at(t + (flip ? 1 : 2));
      if (!vertex(a, v[0]) || !vertex(b, v[1]) || !vertex(c, v[2])) {
        out.truncated = true;
        continue;
      }
      for (int k = 0; k < 3; ++k) {
        for (int j = 0; j < 3; ++j) out.positions.push_back(static_cast<float>(v[k][j]));
        out.bounds_min.x = std::min(out.bounds_min.x, v[k][0]);
        out.bounds_min.y = std::min(out.bounds_min.y, v[k][1]);
        out.bounds_min.z = std::min(out.bounds_min.z, v[k][2]);
        out.bounds_max.x = std::max(out.bounds_max.x, v[k][0]);
        out.bounds_max.y = std::max(out.bounds_max.y, v[k][1]);
        out.bounds_max.z = std::max(out.bounds_max.z, v[k][2]);
      }
      out.tri_material.push_back(slot);
    }
    return true;
  }

  bool walk(int node_index, const Mat4& parent, int depth, std::size_t default_slot) {
    if (depth > kMaxNodeDepth) {
      err = "node hierarchy too deep (cycle?)";
      return false;
    }
    const JsonValue* node = array_item("nodes", node_index);
    if (!node || !node->is_object()) {
      err = "node index out of range";
      return false;
    }
    const Mat4 world = mul(parent, node_local_matrix(*node));
    if (const JsonValue* mi = node->get("mesh"); mi && mi->is_number()) {
      const JsonValue* mesh = array_item("meshes", mi->as_int(-1));
      if (!mesh) {
        err = "mesh index out of range";
        return false;
      }
      if (const JsonValue* prims = mesh->get("primitives"); prims && prims->is_array()) {
        for (const auto& prim : *prims->as_array()) {
          if (!prim.is_object()) continue;
          if (!emit_primitive(prim, world, default_slot)) return false;
        }
      }
    }
    if (const JsonValue* kids = node->get("children"); kids && kids->is_array()) {
      for (const auto& k : *kids->as_array()) {
        if (!k.is_number()) continue;
        if (!walk(k.as_int(-1), world, depth + 1, default_slot)) return false;
      }
    }
    return true;
  }
};

void read_materials(const JsonValue& root, std::vector<MeshMaterial>& mats) {
  mats.clear();
  if (const JsonValue* arr = root.get("materials"); arr && arr->is_array()) {
    for (const auto& m : *arr->as_array()) {
      MeshMaterial mm;
      mm.name = m.str_or("name");
      if (const JsonValue* pbr = m.get("pbrMetallicRoughness"); pbr && pbr->is_object()) {
        double c[4];
        if (read_number_array(pbr->get("baseColorFactor"), c, 4)) {
          for (int i = 0; i < 4; ++i) mm.base[i] = static_cast<float>(std::clamp(c[i], 0.0, 1.0));
        }
      }
      double e[3];
      if (read_number_array(m.get("emissiveFactor"), e, 3)) {
        double strength = 1.0;
        if (const JsonValue* ext = m.get("extensions"); ext && ext->is_object()) {
          if (const JsonValue* es = ext->get("KHR_materials_emissive_strength"); es && es->is_object()) {
            strength = std::clamp(es->dbl_or("emissiveStrength", 1.0), 0.0, 100.0);
          }
        }
        for (int i = 0; i < 3; ++i) {
          mm.emissive[i] = static_cast<float>(std::clamp(e[i] * strength, 0.0, 4.0));
        }
      }
      if (const JsonValue* ds = m.get("doubleSided"); ds && ds->is_bool()) {
        mm.double_sided = std::get<bool>(ds->data);
      }
      mats.push_back(std::move(mm));
    }
  }
  MeshMaterial fallback;
  fallback.name = "default";
  mats.push_back(fallback);
}

}  // namespace

bool parse_glb_mesh(const std::vector<std::uint8_t>& bytes, MeshData& out, std::string* error_out,
                    int max_triangles) {
  out = MeshData{};
  auto fail = [&](const std::string& e) {
    if (error_out) *error_out = e;
    out = MeshData{};
    return false;
  };
  if (bytes.size() < 20) return fail("truncated GLB header");
  const std::uint8_t* p = bytes.data();
  if (rd_u32(p) != kGlbMagic) return fail("invalid GLB magic header");
  if (rd_u32(p + 4) != 2u) return fail("unsupported glTF binary version (expected 2)");
  const std::size_t total = std::min<std::size_t>(rd_u32(p + 8), bytes.size());
  const std::size_t json_len = rd_u32(p + 12);
  if (rd_u32(p + 16) != kChunkJson || json_len > total - 20) return fail("corrupt GLB JSON chunk");

  const std::uint8_t* bin = nullptr;
  std::size_t bin_len = 0;
  std::size_t off = 20 + json_len;
  while (off + 8 <= total) {
    const std::size_t clen = rd_u32(p + off);
    const std::uint32_t ctype = rd_u32(p + off + 4);
    if (clen > total - off - 8) return fail("corrupt GLB chunk length");
    if (ctype == kChunkBin) {
      bin = p + off + 8;
      bin_len = clen;
      break;
    }
    off += 8 + clen;
  }

  JsonValue root;
  std::string perr;
  const std::string_view json(reinterpret_cast<const char*>(p + 20), json_len);
  if (!JsonParser(json).parse(root, &perr) || !root.is_object()) {
    return fail("invalid GLB embedded JSON: " + perr);
  }

  read_materials(root, out.materials);
  const std::size_t default_slot = out.materials.size() - 1;
  constexpr double kInf = std::numeric_limits<double>::infinity();
  out.bounds_min = {kInf, kInf, kInf};
  out.bounds_max = {-kInf, -kInf, -kInf};

  Reader rd{root, bin, bin_len, out, std::max(1, max_triangles), {}, {}};

  // Root nodes: the default scene's list, else every node no other node lists as a child.
  std::vector<int> roots;
  const JsonValue* scenes = root.get("scenes");
  if (scenes && scenes->is_array() && !scenes->as_array()->empty()) {
    int scene_idx = root.int_or("scene", 0);
    if (scene_idx < 0 || static_cast<std::size_t>(scene_idx) >= scenes->as_array()->size()) scene_idx = 0;
    const JsonValue& sc = (*scenes->as_array())[static_cast<std::size_t>(scene_idx)];
    if (const JsonValue* ns = sc.get("nodes"); ns && ns->is_array()) {
      for (const auto& n : *ns->as_array()) {
        if (n.is_number()) roots.push_back(n.as_int(-1));
      }
    }
  } else if (const JsonValue* nodes = root.get("nodes"); nodes && nodes->is_array()) {
    std::vector<bool> is_child(nodes->as_array()->size(), false);
    for (const auto& n : *nodes->as_array()) {
      if (const JsonValue* kids = n.get("children"); kids && kids->is_array()) {
        for (const auto& k : *kids->as_array()) {
          const int ki = k.as_int(-1);
          if (ki >= 0 && static_cast<std::size_t>(ki) < is_child.size()) is_child[static_cast<std::size_t>(ki)] = true;
        }
      }
    }
    for (std::size_t i = 0; i < is_child.size(); ++i) {
      if (!is_child[i]) roots.push_back(static_cast<int>(i));
    }
  }

  if (!roots.empty() && !bin) return fail("GLB has nodes but no BIN chunk");
  for (int r : roots) {
    if (!rd.walk(r, identity(), 0, default_slot)) return fail(rd.err);
    if (out.truncated) break;
  }
  if (out.empty()) {
    out.bounds_min = {0, 0, 0};
    out.bounds_max = {0, 0, 0};
    if (error_out) *error_out = "GLB contains no triangles";
    return false;
  }
  return true;
}

bool load_glb_mesh(const std::filesystem::path& path, MeshData& out, std::string* error_out,
                   int max_triangles) {
  out = MeshData{};
  std::string verr;
  if (!validate_local_gltf_path(path, {}, &verr)) {
    if (error_out) *error_out = verr;
    return false;
  }
  std::error_code ec;
  const auto size = std::filesystem::file_size(path, ec);
  if (ec || size < 20) {
    if (error_out) *error_out = "model file is empty or truncated";
    return false;
  }
  if (size > 256ull * 1024ull * 1024ull) {
    if (error_out) *error_out = "GLB exceeds 256 MB limit";
    return false;
  }
  std::ifstream in(path, std::ios::binary);
  if (!in.is_open()) {
    if (error_out) *error_out = "unable to open local model file";
    return false;
  }
  std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
  in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size));
  if (static_cast<std::uintmax_t>(in.gcount()) != size) {
    if (error_out) *error_out = "short read on model file";
    return false;
  }
  return parse_glb_mesh(bytes, out, error_out, max_triangles);
}

}  // namespace rp::dashboard::atlas_buildings
