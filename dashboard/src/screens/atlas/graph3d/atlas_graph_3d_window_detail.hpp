// Internal style helper shared by the atlas_graph_3d_window*.cpp files.
#pragma once

#include <QString>

#include "screens/atlas/common/atlas_style.hpp"

namespace rp::dashboard::atlas_graph_3d::detail_graph_3d_window {

inline QString button_style(bool active) {
  return QStringLiteral(
      "QPushButton { background: %1; color: %2; border: 1px solid %3; "
      "border-radius: @radius_sm; padding: @space_xs @space_lg; font-size: @fs_caption; }"
      "QPushButton:hover { background: %4; border-color: @accent; }"
      "QPushButton:focus { border-color: @focus_ring; }"
      "QPushButton:disabled { background: @disabled_bg; color: @disabled_text; "
      "border-color: @border; }")
      .arg(active ? "@accent" : "@button_bg", active ? "@accent_text" : "@button_text",
           active ? "@accent" : "@button_border", active ? "@accent_hover" : "@button_hover");
}

}  // namespace rp::dashboard::atlas_graph_3d::detail_graph_3d_window
