#include "screens/studio/studio_glb.hpp"

#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMatrix4x4>
#include <QQuaternion>
#include <QSet>
#include <QtEndian>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace rp::dashboard::studio {
namespace fl = figure_lab;
namespace {
constexpr quint32 kMagic = 0x46546c67;
constexpr quint32 kJson = 0x4e4f534a;
constexpr quint32 kBin = 0x004e4942;

struct Container {
  QJsonObject root;
  QByteArray bin;
};

StudioGlb failure(const QString& message) { return {{}, {}, {}, message, {}}; }
quint32 u32(const char* p) { return qFromLittleEndian<quint32>(p); }
void append32(QByteArray& data, quint32 value) {
  const auto le = qToLittleEndian(value);
  data.append(reinterpret_cast<const char*>(&le), 4);
}

QString unpack(const QByteArray& bytes, Container& out) {
  const auto* p = bytes.constData();
  if (bytes.size() < 28 || u32(p) != kMagic || u32(p + 4) != 2 || u32(p + 8) != bytes.size() ||
      u32(p + 16) != kJson) return "Expected a complete GLB 2.0 file";
  const qsizetype size = u32(p + 12);
  if (size % 4 || size > bytes.size() - 28 || u32(p + 24 + size) != kBin ||
      u32(p + 20 + size) != bytes.size() - size - 28) return "Invalid GLB chunks";
  out.root = QJsonDocument::fromJson(bytes.mid(20, size)).object();
  if (out.root["asset"].toObject()["version"].toString() != "2.0")
    return "Invalid glTF document";
  for (const auto& group : {"buffers", "images"}) {
    for (const auto& item : out.root[group].toArray()) {
      const auto uri = item.toObject()["uri"].toString();
      if (!uri.isEmpty() && !uri.startsWith("data:")) return "Embed external files in the GLB first";
    }
  }
  out.bin = bytes.mid(28 + size);
  return {};
}

QString restrictions(const QJsonObject& root) {
  if (!root["skins"].toArray().isEmpty() || !root["animations"].toArray().isEmpty())
    return "Rigged or animated model · use Blender to edit the bind pose";
  if (root["buffers"].toArray().size() != 1)
    return "Compressed or multi-buffer model · send to Blender and return an unpacked GLB";
  for (const auto& name : root["extensionsUsed"].toArray()) {
    if (name.toString().contains("compression") || name.toString().contains("instancing"))
      return "Compressed or instanced model · expand in Blender before editing";
  }
  for (const auto& mesh : root["meshes"].toArray()) {
    for (const auto& p : mesh.toObject()["primitives"].toArray()) {
      if (p.toObject().contains("targets")) return "Morph targets · edit shape keys in Blender";
    }
  }
  return {};
}

QByteArray pack(Container& container) {
  auto buffers = container.root["buffers"].toArray();
  auto first = buffers[0].toObject();
  first["byteLength"] = container.bin.size();
  buffers[0] = first;
  container.root["buffers"] = buffers;
  auto json = QJsonDocument(container.root).toJson(QJsonDocument::Compact);
  while (json.size() % 4) json.append(' ');
  while (container.bin.size() % 4) container.bin.append(char(0));
  QByteArray out;
  append32(out, kMagic);
  append32(out, 2);
  append32(out, 28 + json.size() + container.bin.size());
  append32(out, json.size());
  append32(out, kJson);
  out += json;
  append32(out, container.bin.size());
  append32(out, kBin);
  out += container.bin;
  return out;
}

QMatrix4x4 transform(const QJsonObject& node) {
  QMatrix4x4 m;
  const auto matrix = node["matrix"].toArray();
  if (matrix.size() == 16) {
    for (int i = 0; i < 16; ++i) m(i % 4, i / 4) = matrix[i].toDouble();
    return m;
  }
  const auto t = node["translation"].toArray();
  const auto q = node["rotation"].toArray();
  const auto s = node["scale"].toArray();
  if (t.size() == 3) m.translate(t[0].toDouble(), t[1].toDouble(), t[2].toDouble());
  if (q.size() == 4) m.rotate(QQuaternion(q[3].toDouble(), q[0].toDouble(), q[1].toDouble(),
                                          q[2].toDouble()).normalized());
  if (s.size() == 3) m.scale(s[0].toDouble(), s[1].toDouble(), s[2].toDouble());
  return m;
}

struct Channel {
  int count = 0, stride = 0, size = 0, type = 0, width = 0;
  qsizetype start = 0;
  bool normalized = false;
  QByteArray values;
  std::array<double, 3> low{}, high{};

  bool bind(const Container& file, int index, int components) {
    const auto a = file.root["accessors"].toArray().at(index).toObject();
    const auto view = file.root["bufferViews"].toArray().at(a["bufferView"].toInt(-1)).toObject();
    if (a.contains("sparse") || view.isEmpty() || view["buffer"].toInt() != 0 ||
        a["type"].toString() != (components == 3 ? "VEC3" : "VEC4")) return false;
    count = a["count"].toInt();
    type = a["componentType"].toInt();
    normalized = a["normalized"].toBool();
    width = components;
    if (type != 5126 && (type < 5120 || type > 5123)) return false;
    size = type == 5126 ? 4 : type >= 5122 ? 2 : 1;
    stride = view["byteStride"].toInt(size * width);
    const qint64 offset = a["byteOffset"].toInt();
    const qint64 base = view["byteOffset"].toInt();
    start = base + offset;
    const qint64 length = view["byteLength"].toInt();
    return count > 0 && count <= 18000000 && stride >= size * width && stride <= 256 &&
           offset >= 0 && base >= 0 && base + length <= file.bin.size() &&
           offset + qint64(count - 1) * stride + size * width <= length;
  }

  double read(const QByteArray& bin, int i, int axis) const {
    const char* p = bin.constData() + start + qint64(stride) * i + axis * size;
    if (type == 5126) return qFromLittleEndian<float>(p);
    const bool sign = type == 5120 || type == 5122;
    const int range = size == 1 ? 256 : 65536;
    int v = size == 1 ? int(quint8(*p)) : int(qFromLittleEndian<quint16>(p));
    if (sign && v >= range / 2) v -= range;
    return normalized ? std::max(-1., v / double((sign ? range / 2 : range) - 1)) : v;
  }
  QVector3D vector(const QByteArray& bin, int i) const {
    return QVector3D(read(bin, i, 0), read(bin, i, 1), read(bin, i, 2));
  }
  bool push(QVector3D point, float w = 0) {
    const bool first = values.isEmpty();
    for (int axis = 0; axis < width; ++axis) {
      const float v = axis == 3 ? w : point[axis];
      if (!std::isfinite(v)) return false;
      const float le = qToLittleEndian(v);
      values.append(reinterpret_cast<const char*>(&le), 4);
      if (axis == 3) continue;
      if (first || v < low[axis]) low[axis] = v;
      if (first || v > high[axis]) high[axis] = v;
    }
    return true;
  }
  int append(Container& file, bool position) const {
    auto views = file.root["bufferViews"].toArray();
    auto accessors = file.root["accessors"].toArray();
    while (file.bin.size() % 4) file.bin.append(char(0));
    QJsonObject a{{"bufferView", views.size()}, {"count", count}, {"componentType", 5126},
                  {"type", width == 3 ? "VEC3" : "VEC4"}};
    if (position) {
      a["min"] = QJsonArray{low[0], low[1], low[2]};
      a["max"] = QJsonArray{high[0], high[1], high[2]};
    }
    views.append(QJsonObject{{"buffer", 0}, {"byteOffset", file.bin.size()},
                            {"byteLength", values.size()}, {"target", 34962}});
    file.bin += values;
    accessors.append(a);
    file.root["bufferViews"] = views;
    file.root["accessors"] = accessors;
    return int(accessors.size()) - 1;
  }
};

QVector3D mul(const QMatrix3x3& m, const QVector3D& v) {
  return {m(0,0)*v.x()+m(0,1)*v.y()+m(0,2)*v.z(), m(1,0)*v.x()+m(1,1)*v.y()+m(1,2)*v.z(),
          m(2,0)*v.x()+m(2,1)*v.y()+m(2,2)*v.z()};
}

// Normals use the inverse transpose of the local deformation Jacobian.
// Tangents follow the forward Jacobian. Neither is translated as a point.
bool deform(Container& file, QJsonObject& attr, const QMatrix4x4& world,
            const fl::ProportionEdit& edit) {
  bool ok = false;
  const auto back = world.inverted(&ok);
  Channel pos, normal, tangent;
  if (!ok || !pos.bind(file, attr["POSITION"].toInt(-1), 3)) return false;
  if (attr.contains("NORMAL") && (!normal.bind(file, attr["NORMAL"].toInt(-1), 3) ||
                                  normal.count != pos.count)) return false;
  if (attr.contains("TANGENT") && (!tangent.bind(file, attr["TANGENT"].toInt(-1), 4) ||
                                   tangent.count != pos.count)) return false;
  const auto toWorld = world.normalMatrix(), toLocal = back.normalMatrix();
  for (int i = 0; i < pos.count; ++i) {
    const auto p = world.map(pos.vector(file.bin, i));
    const auto q = edit.world_point({p.x(), p.y(), p.z()});
    if (!pos.push(back.map(QVector3D(q.x, q.y, q.z)))) return false;
    if (!normal.count && !tangent.count) continue;
    const double x = p.x() - edit.origin.x, y = p.y() - edit.origin.y, z = p.z() - edit.origin.z;
    const double h = edit.span * 1e-5;
    const auto factors = edit.local_scale(x, y);
    const auto left = edit.local_scale(x - h, y), right = edit.local_scale(x + h, y);
    const auto above = edit.local_scale(x, y + h), below = edit.local_scale(x, y - h);
    const double xx = factors.width + x * (right.width - left.width) / (2 * h);
    const double zx = z * (right.depth - left.depth) / (2 * h);
    const double xy = x * (above.width - below.width) / (2 * h);
    const double zy = z * (above.depth - below.depth) / (2 * h);
    const double sy = y > edit.sole && y < edit.sole + edit.span ? edit.profile.height_scale : 1.;
    if (!(xx > 0)) return false;
    if (normal.count) {
      const auto n = mul(toWorld, normal.vector(file.bin, i));
      const double nz = n.z() / factors.depth, nx = (n.x() - zx * nz) / xx;
      const QVector3D updated(nx, (n.y() - xy * nx - zy * nz) / sy, nz);
      if (!normal.push(mul(toLocal, updated).normalized())) return false;
    }
    if (tangent.count) {
      const auto v = world.mapVector(tangent.vector(file.bin, i));
      const QVector3D updated(v.x()*xx + xy*v.y(), v.y()*sy,
                              v.z()*factors.depth + zx*v.x() + zy*v.y());
      if (!tangent.push(back.mapVector(updated).normalized(), tangent.read(file.bin, i, 3))) return false;
    }
  }
  attr["POSITION"] = pos.append(file, true);
  if (normal.count) attr["NORMAL"] = normal.append(file, false);
  if (tangent.count) attr["TANGENT"] = tangent.append(file, false);
  return true;
}

bool walk(Container& file, QJsonArray& meshes, const QJsonArray& nodes, int i,
          const QMatrix4x4& parent, const fl::ProportionEdit& edit, QSet<int>& seen, int depth) {
  if (depth > 64 || i < 0 || i >= nodes.size() || seen.contains(i)) return false;
  seen.insert(i);
  const auto node = nodes.at(i).toObject();
  const auto world = parent * transform(node);
  if (node.contains("mesh")) {
    const int index = node["mesh"].toInt(-1);
    if (index < 0 || index >= meshes.size() || seen.contains(-index - 1)) return false;
    seen.insert(-index - 1);
    auto mesh = meshes[index].toObject();
    auto primitives = mesh["primitives"].toArray();
    for (int j = 0; j < primitives.size(); ++j) {
      auto prim = primitives[j].toObject();
      auto attr = prim["attributes"].toObject();
      if (prim["mode"].toInt(4) != 4 || !deform(file, attr, world, edit)) return false;
      prim["attributes"] = attr;
      primitives[j] = prim;
    }
    mesh["primitives"] = primitives;
    meshes[index] = mesh;
  }
  for (const auto& child : node["children"].toArray())
    if (!walk(file, meshes, nodes, child.toInt(-1), world, edit, seen, depth + 1)) return false;
  return true;
}
}  // namespace

QString sha256(const QByteArray& data) {
  return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}

StudioGlb readGlb(const QByteArray& data) {
  Container file;
  const auto error = unpack(data, file);
  if (!error.isEmpty()) return failure(error);
  auto mesh = std::make_shared<fl::FigureMesh>();
  std::string why;
  if (!fl::parse_figure_glb({data.begin(), data.end()}, *mesh, &why, fl::kStudyTriangleLimit))
    return failure(QString::fromStdString(why));
  if (mesh->truncated) return failure("Incomplete mesh · export blocked");
  return {data, sha256(data), mesh, {}, restrictions(file.root)};
}

StudioGlb openGlb(const QString& path) {
  QFile in(path);
  if (!in.open(QIODevice::ReadOnly)) return failure(in.errorString());
  if (in.size() > 512 * 1024 * 1024) return failure("GLB exceeds 512 MiB");
  return readGlb(in.readAll());
}

StudioGlb bakeGlb(const StudioGlb& original, const fl::ProportionEdit& edit) {
  if (!original.ok() || original.mesh->truncated || sha256(original.bytes) != original.hash)
    return failure("Source model changed or incomplete");
  if (edit.profile.is_identity()) return original;
  if (!original.readOnly.isEmpty()) return failure(original.readOnly);
  if (!edit.valid()) return failure("Check the scale and band order");
  Container file;
  const auto error = unpack(original.bytes, file);
  if (!error.isEmpty()) return failure(error);
  auto meshes = file.root["meshes"].toArray();
  const auto nodes = file.root["nodes"].toArray();
  auto roots = file.root["scenes"].toArray().at(file.root["scene"].toInt()).toObject()["nodes"].toArray();
  if (file.root["scenes"].toArray().isEmpty()) {
    QSet<int> children;
    for (const auto& n : nodes)
      for (const auto& c : n.toObject()["children"].toArray()) children.insert(c.toInt());
    for (int i = 0; i < nodes.size(); ++i) if (!children.contains(i)) roots.append(i);
  }
  QSet<int> seen;
  for (const auto& root : roots)
    if (!walk(file, meshes, nodes, root.toInt(-1), {}, edit, seen, 0))
      return failure("Cannot bake this mesh hierarchy safely · expand instances in Blender");
  file.root["meshes"] = meshes;
  auto result = readGlb(pack(file));
  if (!result.ok()) return result;
  const auto& src = *original.mesh;
  const auto& dst = *result.mesh;
  if (src.positions.size() != dst.positions.size() || src.tri_material != dst.tri_material)
    return failure("Export changed mesh topology or material bindings");
  const auto tolerance = edit.span * 1e-5;
  for (size_t i = 0; i < src.positions.size(); i += 3) {
    const auto p = edit.figure_point({src.positions[i], src.positions[i + 1], src.positions[i + 2]});
    const double dx = dst.positions[i] + dst.origin.x - src.origin.x - p.x;
    const double dy = dst.positions[i + 1] + dst.origin.y - src.origin.y - p.y;
    const double dz = dst.positions[i + 2] + dst.origin.z - src.origin.z - p.z;
    if (!(std::hypot(dx, dy, dz) <= tolerance))
      return failure("Export verification failed · a vertex differs from the preview");
  }
  return result;
}
}  // namespace rp::dashboard::studio
