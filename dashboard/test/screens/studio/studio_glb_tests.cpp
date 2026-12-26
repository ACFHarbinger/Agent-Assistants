#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointF>
#include <QTemporaryDir>
#include <QtEndian>

#include <cmath>
#include <iostream>

#include "screens/studio/studio_glb.hpp"

using namespace rp::dashboard;
namespace {
int failures = 0;
#define CHECK(test) do { if (!(test)) { std::cerr << __LINE__ << " failed " #test "\n"; ++failures; } } while (false)

template <class T>
void append(QByteArray& out, T number) {
  const T value = qToLittleEndian(number);
  out.append(reinterpret_cast<const char*>(&value), sizeof(T));
}

// Two indexed triangles under a translated parent and a scaled child.
// The vertex buffer interleaves position, normal, tangent and UV.
QByteArray sample(const QJsonObject& extra = {}) {
  auto object = QJsonDocument::fromJson(R"({
    "asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],
    "nodes":[{"translation":[3,-2,4],"children":[1]},{"mesh":0,"scale":[1,2,1]}],
    "meshes":[{"primitives":[{"attributes":{"POSITION":0,"NORMAL":1,"TANGENT":2,"TEXCOORD_0":3},
      "indices":4,"material":0}]}],
    "materials":[{"name":"linen","pbrMetallicRoughness":{"baseColorFactor":[1,0.5,0.2,1]}}],
    "buffers":[{"byteLength":204}],
    "bufferViews":[{"buffer":0,"byteLength":192,"byteStride":48,"target":34962},
                   {"buffer":0,"byteOffset":192,"byteLength":12,"target":34963}],
    "accessors":[
      {"bufferView":0,"componentType":5126,"count":4,"type":"VEC3","min":[-0.5,0,0],"max":[0.5,1,0]},
      {"bufferView":0,"componentType":5126,"count":4,"type":"VEC3","byteOffset":12},
      {"bufferView":0,"componentType":5126,"count":4,"type":"VEC4","byteOffset":24},
      {"bufferView":0,"componentType":5126,"count":4,"type":"VEC2","byteOffset":40},
      {"bufferView":1,"componentType":5123,"count":6,"type":"SCALAR"}]
  })").object();
  for (auto it = extra.begin(); it != extra.end(); ++it) object[it.key()] = it.value();
  auto json = QJsonDocument(object).toJson(QJsonDocument::Compact);
  while (json.size() % 4) json.append(' ');
  QByteArray bin;
  for (const auto& p : {QPointF(-.5, 0), QPointF(.5, 0), QPointF(.5, .72), QPointF(-.5, 1)}) {
    for (double v : {p.x(), p.y(), 0., 0., 0., 1., 1., 0., 0., -1., p.x()+.5, p.y()})
      append(bin, float(v));
  }
  for (int i : {0, 1, 2, 0, 2, 3}) append(bin, quint16(i));
  QByteArray glb;
  for (auto n : {0x46546c67u, 2u, quint32(28 + json.size() + bin.size()), quint32(json.size()), 0x4e4f534au})
    append(glb, n);
  glb += json;
  append(glb, quint32(bin.size()));
  append(glb, 0x004e4942u);
  return glb + bin;
}

QJsonObject metadata(const QByteArray& glb) {
  return QJsonDocument::fromJson(glb.mid(20, qFromLittleEndian<quint32>(glb.constData() + 12))).object();
}
}  // namespace

int main() {
  const auto src = studio::readGlb(sample());
  if (!src.ok()) return 1;
  CHECK(src.mesh->triangle_count() == 2 && std::abs(src.mesh->height - 2.) < 1e-6);
  figure_lab::ProportionEdit edit;
  edit.origin = src.mesh->origin;
  edit.span = src.mesh->height;
  edit.profile.height_scale = 1.05;
  edit.profile.bands[0] = {1.1, 0.9};
  const auto out = studio::bakeGlb(src, edit);
  if (!out.ok()) {
    std::cerr << out.error.toStdString() << "\n";
    return 1;
  }
  CHECK(std::abs(out.mesh->height - 2.1) < 1e-5);
  CHECK(out.bytes.contains(src.bytes.right(204)));
  const auto before = metadata(src.bytes), after = metadata(out.bytes);
  for (auto key : {"materials", "nodes", "scenes"}) CHECK(before[key] == after[key]);
  const auto primitive = after["meshes"].toArray().first().toObject()["primitives"].toArray().first().toObject();
  const auto attr = primitive["attributes"].toObject();
  CHECK(primitive["indices"] == 4 && primitive["material"] == 0 && attr["TEXCOORD_0"] == 3);
  const auto data = out.bytes.mid(28 + qFromLittleEndian<quint32>(out.bytes.constData() + 12));
  const auto value = [&](const char* key, int index) {
    const auto a = after["accessors"].toArray().at(attr[key].toInt()).toObject();
    CHECK(attr[key].toInt() >= 5 && a["count"] == 4);
    const auto view = after["bufferViews"].toArray().at(a["bufferView"].toInt()).toObject();
    const auto offset = view["byteOffset"].toInt() + 4*index;
    if (offset < 0 || offset > data.size() - 4) return -99.f;
    return qFromLittleEndian<float>(data.constData() + offset);
  };
  CHECK(std::abs(value("POSITION", 6) - .55f) < 0.00001);
  CHECK(value("NORMAL", 8) == 1 && value("TANGENT", 8) == 1 && value("TANGENT", 11) == -1);

  auto stale = src;
  stale.hash.clear();
  CHECK(!studio::bakeGlb(stale, edit).ok());
  const auto rig = studio::readGlb(sample({{"skins", QJsonArray{QJsonObject{{"joints", QJsonArray{0}}}}}}));
  CHECK(rig.ok() && !rig.readOnly.isEmpty());
  CHECK(studio::bakeGlb(rig, {}).bytes == rig.bytes && !studio::bakeGlb(rig, edit).ok());
  CHECK(!studio::readGlb(sample({{"images", QJsonArray{QJsonObject{{"uri", "outside.png"}}}}})).ok());
  QTemporaryDir directory;
  if (!directory.isValid()) return 1;
  const auto weights = studio::sendToBlender(directory.path(), rig, studio::Handoff::Rig);
  const auto sculpt = studio::sendToBlender(directory.path(), out, studio::Handoff::Sculpt);
  CHECK(weights.error.isEmpty() && weights.task.contains("weights") && weights.digest == rig.hash);
  CHECK(sculpt.error.isEmpty() && sculpt.task.contains("Sculpt") && sculpt.digest == out.hash);
  std::cout << failures << " GLB failures\n";
  return failures ? 1 : 0;
}
