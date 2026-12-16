// Internal style helpers shared by the atlas_building_viewer*.cpp files.
#pragma once

#include <QString>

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
  const QString c = raw_conf.trimmed().toLower();
  if (c == QStringLiteral("overseer") || c == QStringLiteral("overseer_reviewed")) {
    return QStringLiteral(
        "background: #3a2b12; color: #f6d37b; border: 1px solid #d9a74a; "
        "border-radius: 8px; padding: 2px 8px; font-size: 10px; font-weight: 600;");
  }
  if (c == QStringLiteral("drafted")) {
    return QStringLiteral(
        "background: #152d36; color: #8ee2f7; border: 1px dashed #48b6d4; "
        "border-radius: 8px; padding: 2px 8px; font-size: 10px; font-weight: 600;");
  }
  if (c == QStringLiteral("inferred")) {
    return QStringLiteral(
        "background: #3b2312; color: #f7ba74; border: 1px dashed #e38b3b; "
        "border-radius: 8px; padding: 2px 8px; font-size: 10px; font-weight: 600;");
  }
  return QStringLiteral(
      "background: #2d2220; color: #d4c3b3; border: 1px dashed #8c7565; "
      "border-radius: 8px; padding: 2px 8px; font-size: 10px; font-weight: 600;");
}

}  // namespace rp::dashboard::atlas_buildings::detail_building_viewer
