// Internal style helper shared by the atlas_graph_3d_window*.cpp files.
#pragma once

#include <QString>

namespace rp::dashboard::atlas_graph_3d::detail_graph_3d_window {

inline QString button_style(bool active, const QString& active_bg = "#3d2914",
                     const QString& active_border = "#d9a74a",
                     const QString& active_fg = "#fbe2a1") {
  if (active) {
    return QStringLiteral(
               "QPushButton { background: %1; color: %3; border: 1px solid %2; "
               "border-radius: 6px; padding: 4px 10px; font-weight: 600; font-size: 11px; }"
               "QPushButton:hover { background: #4c331a; }")
        .arg(active_bg, active_border, active_fg);
  }
  return QStringLiteral(
      "QPushButton { background: #211813; color: #d8c7b5; border: 1px solid #4a3527; "
      "border-radius: 6px; padding: 4px 10px; font-size: 11px; }"
      "QPushButton:hover { background: #2e221b; border-color: #8c6a4a; color: #f6e7d4; }"
      "QPushButton:disabled { color: #6e5c4e; border-color: #32241c; }");
}

}  // namespace rp::dashboard::atlas_graph_3d::detail_graph_3d_window
