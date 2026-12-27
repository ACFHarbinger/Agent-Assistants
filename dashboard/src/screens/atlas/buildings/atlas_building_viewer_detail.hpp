// Internal style helpers shared by the atlas_building_viewer*.cpp files.
#pragma once

#include <QString>

#include "screens/atlas/common/atlas_data_colors_qt.hpp"

namespace rp::dashboard::atlas_buildings::detail_building_viewer {

// Set once on the parent bar. QPushButton tracks :checked and :disabled itself.
inline QString pill_btn_style(bool compact) {
  return QStringLiteral(
      "QPushButton { background: @surface_alt; color: @text_secondary; border: 1px solid @border; "
      "border-radius: @radius_sm; padding: %1; font-size: @fs_caption; }"
      "QPushButton:hover { background: @surface_hover; border-color: @border_strong; color: @text; }"
      "QPushButton:checked { background: @accent_soft; color: @text; border-color: @accent; "
      "font-weight: 600; }"
      "QPushButton:checked:hover { border-color: @accent_hover; }"
      "QPushButton:focus { border-color: @accent; }"
      "QPushButton:disabled { background: @disabled_bg; color: @disabled_text; border-color: @border; }")
      .arg(compact ? QStringLiteral("@space_xxs @space_md")
                   : QStringLiteral("@space_xs @space_lg"));
}

inline QString provenance_warning_style() {
  return QStringLiteral(
      "background: @warn_bg; color: @warn; border: 1px dashed @warn; "
      "border-radius: @radius_sm; padding: @space_xxs @space_md; "
      "font-size: @fs_micro; font-weight: 600;");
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
