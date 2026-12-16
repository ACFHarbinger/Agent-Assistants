// Internal shading and palette helpers for the scene viewport paint pass.
#pragma once

#include <QColor>
#include <QRectF>

#include <algorithm>
#include <cmath>
#include <string>

#include "scene_viewport.hpp"

namespace rp::dashboard::atlas_scene::detail_scene_viewport_paint {

inline QColor kind_masonry(const std::string& kind) {
  if (kind == "harbour_town") return QColor(78, 86, 92);
  if (kind == "temple") return QColor(118, 102, 82);
  if (kind == "ruins") return QColor(58, 62, 68);
  if (kind == "spires") return QColor(72, 70, 86);
  if (kind == "shrine_gate") return QColor(48, 32, 22);
  if (kind == "courtyard") return QColor(92, 96, 90);
  if (kind == "salon") return QColor(96, 62, 72);
  if (kind == "citadel") return QColor(70, 74, 88);
  return QColor(64, 72, 80);  // blue limestone (street-corner trial palette)
}

namespace ab = rp::dashboard::atlas_buildings;

constexpr double kPi = 3.141592653589793;

struct Rgb {
  double r, g, b;
};

inline Rgb norm3(double x, double y, double z) {
  const double l = std::sqrt(x * x + y * y + z * z);
  return {x / l, y / l, z / l};
}

// Dusk rig shared by the GLB shading: low warm key from the south-west, cool rim from the
// north-east, cool sky / warm ground hemisphere fill. Values are linear.
inline const Rgb kKeyDir = norm3(-0.55, 0.42, 0.72);
inline const Rgb kRimDir = norm3(0.45, 0.30, -0.84);
constexpr Rgb kKeyCol{1.30, 0.80, 0.48};
constexpr Rgb kRimCol{0.34, 0.48, 0.92};
constexpr Rgb kSkyAmb{0.17, 0.20, 0.33};
constexpr Rgb kGroundAmb{0.10, 0.07, 0.06};
constexpr Rgb kFogSrgb{0.30, 0.24, 0.32};

inline double to_srgb(double c) {
  c = std::clamp(c, 0.0, 1.0);
  return c <= 0.0031308 ? c * 12.92 : 1.055 * std::pow(c, 1.0 / 2.4) - 0.055;
}

inline QColor shade_dusk(const ab::MeshMaterial& m, double nx, double ny, double nz, double dist_m) {
  const double k = std::max(0.0, nx * kKeyDir.r + ny * kKeyDir.g + nz * kKeyDir.b);
  const double r = std::max(0.0, nx * kRimDir.r + ny * kRimDir.g + nz * kRimDir.b);
  const double h = 0.5 + 0.5 * ny;
  auto ch = [&](double base, double key, double rim, double sky, double ground, double emis) {
    const double amb = ground + (sky - ground) * h;
    const double lin = base * (amb + key * k + rim * r) + emis;
    return lin / (1.0 + 0.35 * lin);  // soft shoulder so the warm key does not clip
  };
  double cr = to_srgb(ch(m.base[0], kKeyCol.r, kRimCol.r, kSkyAmb.r, kGroundAmb.r, m.emissive[0]));
  double cg = to_srgb(ch(m.base[1], kKeyCol.g, kRimCol.g, kSkyAmb.g, kGroundAmb.g, m.emissive[1]));
  double cb = to_srgb(ch(m.base[2], kKeyCol.b, kRimCol.b, kSkyAmb.b, kGroundAmb.b, m.emissive[2]));
  const double emissive_sum = m.emissive[0] + m.emissive[1] + m.emissive[2];
  const double fog = emissive_sum > 0.05 ? 0.0 : std::clamp((dist_m - 45.0) / 220.0, 0.0, 0.55);
  cr += (kFogSrgb.r - cr) * fog;
  cg += (kFogSrgb.g - cg) * fog;
  cb += (kFogSrgb.b - cb) * fog;
  return QColor::fromRgbF(static_cast<float>(cr), static_cast<float>(cg), static_cast<float>(cb));
}

inline QColor surrounding_color(SurroundingKind kind) {
  switch (kind) {
    case SurroundingKind::Ground:
      return QColor(46, 54, 62);
    case SurroundingKind::Pavement:
      return QColor(64, 72, 80);
    case SurroundingKind::Curb:
      return QColor(102, 102, 94);
    case SurroundingKind::Path:
      return QColor(58, 64, 70);
    case SurroundingKind::Lamp:
      return QColor(28, 32, 36);
    case SurroundingKind::Crate:
      return QColor(78, 48, 24);
    case SurroundingKind::Drain:
      return QColor(22, 24, 26);
  }
  return QColor(50, 56, 62);
}

inline void merge_rect(QRectF& acc, const QRectF& add) {
  if (!add.isValid() || add.isEmpty()) return;
  acc = acc.isValid() ? acc.united(add) : add;
}

}  // namespace rp::dashboard::atlas_scene::detail_scene_viewport_paint
