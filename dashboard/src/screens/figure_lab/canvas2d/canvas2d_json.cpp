// Landmark JSON for the 2D canvas: the contract's "frame", "bands" and "placed" fields.

#include <QJsonArray>
#include <QJsonValue>

#include "screens/figure_lab/canvas2d/figure_canvas2d.hpp"

namespace rp::dashboard::figure_lab {

namespace {

bool known_placed(const QString& name) {
  static const QStringList names{QStringLiteral("crown"), QStringLiteral("floor"),
                                 QStringLiteral("centre"), QStringLiteral("bust"),
                                 QStringLiteral("waist"), QStringLiteral("hips")};
  return names.contains(name);
}

void fail(QString* error, const QString& text) {
  if (error) *error = text;
}

}  // namespace

QJsonObject landmarks_to_json(const CanvasLandmarks& landmarks) {
  QJsonObject frame{{QStringLiteral("centre_x"), landmarks.frame.centre_x},
                    {QStringLiteral("floor_y"), landmarks.frame.floor_y},
                    {QStringLiteral("crown_y"), landmarks.frame.crown_y}};
  QJsonObject bands;
  for (Band b : kBands) {
    bands.insert(QString::fromLatin1(band_name(b)), landmarks.bands[static_cast<int>(b)]);
  }
  QJsonArray placed;
  for (const auto& name : landmarks.placed) placed.append(QString::fromStdString(name));
  return QJsonObject{{QStringLiteral("frame"), frame},
                     {QStringLiteral("bands"), bands},
                     {QStringLiteral("placed"), placed}};
}

std::optional<CanvasLandmarks> landmarks_from_json(const QJsonObject& json, QString* error) {
  const QJsonValue frame_value = json.value(QStringLiteral("frame"));
  if (!frame_value.isObject()) {
    fail(error, QStringLiteral("landmarks have no frame"));
    return std::nullopt;
  }
  const QJsonObject frame = frame_value.toObject();
  CanvasLandmarks lm;
  for (const char* key : {"centre_x", "floor_y", "crown_y"}) {
    if (!frame.value(QLatin1String(key)).isDouble()) {
      fail(error, QStringLiteral("frame.%1 is missing or not a number").arg(QLatin1String(key)));
      return std::nullopt;
    }
  }
  lm.frame.centre_x = frame.value(QStringLiteral("centre_x")).toDouble();
  lm.frame.floor_y = frame.value(QStringLiteral("floor_y")).toDouble();
  lm.frame.crown_y = frame.value(QStringLiteral("crown_y")).toDouble();
  if (!(lm.frame.floor_y > lm.frame.crown_y)) {
    fail(error, QStringLiteral("frame.floor_y must be below frame.crown_y"));
    return std::nullopt;
  }

  const QJsonObject bands = json.value(QStringLiteral("bands")).toObject();
  for (Band b : kBands) {
    const QJsonValue v = bands.value(QLatin1String(band_name(b)));
    if (v.isUndefined() || v.isNull()) continue;  // keep the default height
    if (!v.isDouble() || v.toDouble() <= 0.0 || v.toDouble() >= 1.0) {
      fail(error, QStringLiteral("bands.%1 must be a fraction between 0 and 1")
                      .arg(QLatin1String(band_name(b))));
      return std::nullopt;
    }
    lm.bands[static_cast<int>(b)] = v.toDouble();
  }

  for (const QJsonValue& v : json.value(QStringLiteral("placed")).toArray()) {
    const QString name = v.toString();
    if (known_placed(name)) lm.mark_placed(name.toStdString());
  }
  // Keep bust > waist > hips, as a drag would.
  FigureProfile order;
  order.band_at = lm.bands;
  lm.bands = with_landmarks(order, lm.bands[0], lm.bands[1], lm.bands[2]).band_at;
  return lm;
}

}  // namespace rp::dashboard::figure_lab
