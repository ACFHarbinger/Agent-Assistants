// Internal style helpers shared by the atlas_building_viewer*.cpp files.
#pragma once

#include <QString>

#include "screens/atlas/common/atlas_data_colors_qt.hpp"

namespace rp::dashboard::atlas_buildings::detail_building_viewer {

inline QString pill_btn_style(bool active, const QString& active_bg = "#3d2914",
                       const QString& active_border = "#d9a74a",
                       const QString& active_fg = "#fbe2a1") {
  if (active) {
    return QStringLiteral(
               "QPushButton { background: %1; color: %3; border: 1px solid %2; "
               "border-radius: 7px; padding: 4px 11px; font-weight: 600; font-size: 11px; }"
               "QPushButton:hover { background: #4c331a; }")
        .arg(active_bg, active_border, active_fg);
  }
  return QStringLiteral(
      "QPushButton { background: #211813; color: #d8c7b5; border: 1px solid #4a3527; "
      "border-radius: 7px; padding: 4px 11px; font-size: 11px; }"
      "QPushButton:hover { background: #2e221b; border-color: #8c6a4a; color: #f6e7d4; }"
      "QPushButton:disabled { color: #6e5c4e; border-color: #32241c; }");
}

inline QString compact_pill_btn_style(bool active, const QString& active_bg = "#3d2914",
                               const QString& active_border = "#d9a74a",
                               const QString& active_fg = "#fbe2a1") {
  if (active) {
    return QStringLiteral(
               "QPushButton { background: %1; color: %3; border: 1px solid %2; "
               "border-radius: 6px; padding: 3px 9px; font-weight: 600; font-size: 11px; }"
               "QPushButton:hover { background: #4c331a; }")
        .arg(active_bg, active_border, active_fg);
  }
  return QStringLiteral(
      "QPushButton { background: #211813; color: #d8c7b5; border: 1px solid #4a3527; "
      "border-radius: 6px; padding: 3px 9px; font-size: 11px; }"
      "QPushButton:hover { background: #2e221b; border-color: #8c6a4a; color: #f6e7d4; }"
      "QPushButton:disabled { color: #6e5c4e; border-color: #32241c; }");
}

inline QString conf_chip_style(const QString& raw_conf) {
  atlas::Confidence level = atlas::confidence_of(raw_conf.trimmed().toStdString());
  // The viewer never had a look of its own for "doc": it shows as Open here, as it always did.
  if (level == atlas::Confidence::Doc) level = atlas::Confidence::Open;
  const atlas::ChipColors c = atlas::confidence_chip(level);
  return QStringLiteral("background: %1; color: %2; border: 1px %4 %3; "
                        "border-radius: 8px; padding: 2px 8px; font-size: 10px; font-weight: 600;")
      .arg(atlas::data_qhex(c.fill), atlas::data_qhex(c.text), atlas::data_qhex(c.border),
           c.dashed ? QStringLiteral("dashed") : QStringLiteral("solid"));
}

}  // namespace rp::dashboard::atlas_buildings::detail_building_viewer
